#ifndef CACHE_ALGORITHMS_SET_H
#define CACHE_ALGORITHMS_SET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/*
 * Простое множество строк.
 *
 * Реализация хранит копии переданных строк, поэтому вызывающий код может
 * передавать строковые литералы, локальные буферы и затем свободно менять или
 * освобождать исходные данные. Внутри используется хеш-таблица с открытой
 * адресацией и линейным пробированием.
 *
 * В отличие от helpers/hash_table, этот Set владеет своими значениями:
 * каждая строка копируется при вставке и освобождается при remove/clear/destroy.
 */

/*
 * Максимальная заполненность таблицы перед расширением.
 * Значение меньше 1.0 оставляет свободные бакеты для линейного пробирования.
 */
#define MAX_FULLNESS_RATIO 0.9

/* Базовые коды возврата операций множества. */
#define SET_FALSE 0
#define SET_TRUE 1
#define SET_ALREADY_PRESENT 2

/* Ошибки выделения памяти и некорректных состояний. */
#define SET_MALLOC_FAILED -1
#define SET_CIRCULAR_ERROR -2
#define SET_MALLOC_ERROR -3
#define SET_OCCUPIED_ERROR -4
#define SET_UNEQUAL -5

/* Результаты сравнения множеств по включению и размеру. */
#define SET_LEFT_GREATER 3
#define SET_RIGHT_GREATER 4
#define SET_EQUAL 5


typedef size_t (*HashFunc)(const void *value);
typedef int (*EqualsFunc)(const void *a, const void *b);
typedef void *(*CopyFunc)(const void *value);
typedef void (*DestroyFunc)(void *value);

typedef struct SetEntry {
    char *value;       /* Копия строки, принадлежащая множеству. */
    uint64_t hash;     /* Сохраненный хеш ускоряет сравнение при пробировании. */
    size_t len;        /* Длина строки без завершающего '\0'. */
} SetEntry;

typedef struct {
    SetEntry **members; /* Массив бакетов; NULL означает свободный бакет. */
    size_t capacity;    /* Количество бакетов в таблице. */
    size_t size;        /* Количество реально добавленных элементов. */
} Set;

/*
 * Создает пустое множество.
 * Запрошенная capacity нормализуется до внутреннего минимума.
 */
Set *set_create(size_t capacity);

/* Добавляет строку, переданную как void*, для совместимости со старым API. */
int set_add(Set *set, const void *value);

/*
 * Добавляет строку в множество.
 * Строка копируется, поэтому исходный указатель после вызова не нужен.
 */
int set_add_str(Set *set, const char *value);

/*
 * Удаляет строку по указателю и длине без обязательного завершающего '\0'.
 * После удаления кластер пробирования восстанавливается.
 */
int set_remove(Set *set, const char *value, size_t len);

/* Удаляет обычную null-terminated строку. */
int set_remove_str(Set *set, const char *string);

/* Проверяет наличие строки, переданной как void*, для совместимости. */
int set_contains(Set *set, const void *value);

/* Проверяет наличие строки без изменения множества. */
int set_contains_str(Set *set, const char *string);

/* Освобождает все строки, бакеты и сам объект Set. */
void set_destroy(Set *set);

/* Количество элементов. Для NULL возвращает 0. */
size_t set_size(const Set *set);

/* Удаляет все элементы, но сохраняет capacity и сам объект Set. */
int set_clear(Set *set);

/*
 * Операции над множествами.
 *
 * res должен быть пустым. Это защищает вызывающий код от неявного смешивания
 * старого результата с новым.
 */
int set_union(Set *res, Set *a, Set *b);
int set_intersection(Set *res, Set *a, Set *b);
int set_difference(Set *res, Set *a, Set *b);
int set_symmetric_difference(Set *res, Set *a, Set *b);

/* Проверки отношений включения. */
int set_is_subset(const Set *a, const Set *b);
int set_is_superset(const Set *a, const Set *b);
int set_is_subset_strict(const Set *a, const Set *b);

/* Сравнивает множества: equal, left/right greater или unequal. */
int set_cmp(const Set *a, const Set *b);

/*
 * Возвращает новый массив копий строк.
 * Вызывающий код владеет и массивом, и каждой строкой внутри него.
 */
char **set_to_array(const Set *set, uint64_t *size);

/*
 * Эти функции оставлены публичными для совместимости с исходным заголовком.
 * Обычному пользователю множества они не нужны, но тесты и старый код могут
 * опираться на них напрямую.
 */
uint64_t hashFunc(const void *value, size_t len);
size_t __get_len(const char *value);
int __get_index(Set *set, const void *value, size_t len, uint64_t hash, uint64_t *index);
bool __set_members_equals(const SetEntry *a, const SetEntry *b);

#endif /* CACHE_ALGORITHMS_SET_H */
