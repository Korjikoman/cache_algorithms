#ifndef CACHE_ALGORITHMS_HASH_TABLE_H
#define CACHE_ALGORITHMS_HASH_TABLE_H

#include <stddef.h>

/*
 * Небольшая generic hash table для ключей int и значений void *.
 *
 *
 * Реализация использует открытую адресацию с линейным пробированием:
 *   EMPTY    - слот никогда не использовался, поиск можно остановить;
 *   OCCUPIED - слот содержит пару key/value;
 *   DELETED  - tombstone после удаления, поиск должен идти дальше.
 */

#define HASH_TABLE_FALSE 0
#define HASH_TABLE_TRUE 1
#define HASH_TABLE_INSERTED 2
#define HASH_TABLE_UPDATED 3
#define HASH_TABLE_REMOVED 4

#define HASH_TABLE_ERROR -1
#define HASH_TABLE_MALLOC_FAILED -2

typedef struct HashTableEntry {
    int key;             /* Целочисленный ключ.*/
    void *value;         /* Не владеющий указатель на пользовательские данные. */
    unsigned char state; /* Внутреннее состояние слота: empty/occupied/deleted. */
} HashTableEntry;

typedef struct HashTable {
    HashTableEntry *entries; /* Массив бакетов. */
    size_t capacity;         /* Количество бакетов. */
    size_t size;             /* Количество OCCUPIED-слотов. */
    size_t tombstones;       /* Количество DELETED-слотов. */
} HashTable;

HashTable *hash_table_create(size_t capacity);
void hash_table_destroy(HashTable *table);

int hash_table_put(HashTable *table, int key, void *value);
int hash_table_get(const HashTable *table, int key, void **out_value);
int hash_table_contains(const HashTable *table, int key);
int hash_table_remove(HashTable *table, int key);
void hash_table_clear(HashTable *table);

size_t hash_table_size(const HashTable *table);
size_t hash_table_capacity(const HashTable *table);

#endif /* CACHE_ALGORITHMS_HASH_TABLE_H */
