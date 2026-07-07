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
 */

#define MAX_FULLNESS_RATIO 0.9

#define SET_FALSE 0
#define SET_TRUE 1
#define SET_ALREADY_PRESENT 2

#define SET_MALLOC_FAILED -1
#define SET_CIRCULAR_ERROR -2
#define SET_MALLOC_ERROR -3
#define SET_OCCUPIED_ERROR -4
#define SET_UNEQUAL -5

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

Set *set_create(size_t capacity);
int set_add(Set *set, const void *value);
int set_add_str(Set *set, const char *value);
int set_remove(Set *set, const char *value, size_t len);
int set_remove_str(Set *set, const char *string);
int set_contains(Set *set, const void *value);
int set_contains_str(Set *set, const char *string);
void set_destroy(Set *set);
size_t set_size(const Set *set);
int set_clear(Set *set);

int set_union(Set *res, Set *a, Set *b);
int set_intersection(Set *res, Set *a, Set *b);
int set_difference(Set *res, Set *a, Set *b);
int set_symmetric_difference(Set *res, Set *a, Set *b);
int set_is_subset(const Set *a, const Set *b);
int set_is_superset(const Set *a, const Set *b);
int set_is_subset_strict(const Set *a, const Set *b);
int set_cmp(const Set *a, const Set *b);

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
