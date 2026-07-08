#ifndef CACHE_ALGORITHMS_HASH_TABLE_H
#define CACHE_ALGORITHMS_HASH_TABLE_H

#include <stddef.h>

/*
 * Небольшая generic hash table для ключей int и значений void *.
 *
 * Реализация использует открытую адресацию с линейным пробированием:
 *   EMPTY    - слот никогда не использовался, поиск можно остановить;
 *   OCCUPIED - слот содержит пару key/value;
 *   DELETED  - tombstone после удаления, поиск должен идти дальше.
 *
 * Таблица не владеет value. Она только запоминает переданный указатель, поэтому
 * освобождение или перемещение данных остается ответственностью вызывающего
 * кода. Это важно для cache-алгоритмов: они хранят в таблице указатели на свои
 * внутренние узлы, entries или frames.
 */

/*
 * Коды возврата.
 *
 * HASH_TABLE_FALSE/HASH_TABLE_TRUE используются для get/contains и служебных
 * проверок.
 * HASH_TABLE_INSERTED/HASH_TABLE_UPDATED/HASH_TABLE_REMOVED позволяют отличить
 * вставку нового ключа от обновления существующего.
 */
#define HASH_TABLE_FALSE 0
#define HASH_TABLE_TRUE 1
#define HASH_TABLE_INSERTED 2
#define HASH_TABLE_UPDATED 3
#define HASH_TABLE_REMOVED 4

/* Ошибки аргументов или выделения памяти. */
#define HASH_TABLE_ERROR -1
#define HASH_TABLE_MALLOC_FAILED -2

typedef struct HashTableEntry {
    int key;             /* Целочисленный ключ. */
    void *value;         /* Не владеющий указатель на пользовательские данные. */
    unsigned char state; /* Внутреннее состояние слота: empty/occupied/deleted. */
} HashTableEntry;

typedef struct HashTable {
    HashTableEntry *entries; /* Массив бакетов. */
    size_t capacity;         /* Количество бакетов. */
    size_t size;             /* Количество OCCUPIED-слотов. */
    size_t tombstones;       /* Количество DELETED-слотов. */
} HashTable;

/*
 * Создает таблицу минимум на запрошенную емкость.
 * Реальная capacity может быть увеличена до внутреннего минимума.
 */
HashTable *hash_table_create(size_t capacity);

/* Освобождает массив бакетов и саму таблицу. Значения value не освобождаются. */
void hash_table_destroy(HashTable *table);

/*
 * Добавляет новый key/value или обновляет value существующего key.
 * При необходимости расширяет таблицу и переносит все OCCUPIED-слоты.
 */
int hash_table_put(HashTable *table, int key, void *value);

/*
 * Ищет key. Если out_value не NULL, записывает туда сохраненный void*.
 * Возвращает HASH_TABLE_FALSE, если ключ не найден или таблица некорректна.
 */
int hash_table_get(const HashTable *table, int key, void **out_value);

/* Проверяет наличие ключа без получения value. */
int hash_table_contains(const HashTable *table, int key);

/*
 * Удаляет key и оставляет tombstone, чтобы не разорвать цепочку пробирования.
 */
int hash_table_remove(HashTable *table, int key);

/* Очищает все бакеты, сбрасывая size и tombstones. Capacity сохраняется. */
void hash_table_clear(HashTable *table);

/* Количество OCCUPIED-слотов. Для NULL возвращает 0. */
size_t hash_table_size(const HashTable *table);

/* Количество бакетов. Для NULL возвращает 0. */
size_t hash_table_capacity(const HashTable *table);

#endif /* CACHE_ALGORITHMS_HASH_TABLE_H */
