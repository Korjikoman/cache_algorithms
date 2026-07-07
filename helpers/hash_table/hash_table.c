#include "hash_table.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define HASH_TABLE_MIN_CAPACITY 8
#define HASH_TABLE_MAX_LOAD_NUMERATOR 7
#define HASH_TABLE_MAX_LOAD_DENOMINATOR 10

enum {
    HASH_SLOT_EMPTY = 0,
    HASH_SLOT_OCCUPIED = 1,
    HASH_SLOT_DELETED = 2
};

static size_t normalize_capacity(size_t capacity);
static size_t hash_int_key(int key);
static int hash_table_find_slot(const HashTable *table, int key, size_t *slot, int *found);
static int hash_table_ensure_capacity(HashTable *table);
static int hash_table_rehash(HashTable *table, size_t new_capacity);
static int hash_table_place_without_resize(HashTable *table, int key, void *value);

/* Держим минимальную емкость, чтобы пробирование всегда имело запас слотов. */
static size_t normalize_capacity(size_t capacity) {
    if (capacity < HASH_TABLE_MIN_CAPACITY) {
        return HASH_TABLE_MIN_CAPACITY;
    }

    return capacity;
}

HashTable *hash_table_create(size_t capacity) {
    HashTable *table = (HashTable *)malloc(sizeof(*table));
    if (table == NULL) {
        return NULL;
    }

    table->capacity = normalize_capacity(capacity);
    table->size = 0;
    table->tombstones = 0;
    table->entries = (HashTableEntry *)calloc(table->capacity, sizeof(*table->entries));
    if (table->entries == NULL) {
        free(table);
        return NULL;
    }

    return table;
}

void hash_table_destroy(HashTable *table) {
    if (table == NULL) {
        return;
    }

    free(table->entries);
    free(table);
}

/*
 * SplitMix64-подобное перемешивание битов. Ключ int может быть отрицательным,
 * поэтому сначала приводим его к int64_t, затем к uint64_t.
 */
static size_t hash_int_key(int key) {
    uint64_t value = (uint64_t)(int64_t)key;

    value += 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
    value ^= value >> 31U;

    return (size_t)value;
}

/*
 * Ищет слот для key.
 *   found=1: slot указывает на существующий ключ;
 *   found=0: slot указывает на место для вставки.
 *
 * Первый tombstone запоминается как кандидат на вставку, но поиск продолжается:
 * одинаковый ключ мог лежать дальше в цепочке пробирования.
 */
static int hash_table_find_slot(const HashTable *table, int key, size_t *slot, int *found) {
    if (table == NULL || table->entries == NULL || table->capacity == 0 || slot == NULL || found == NULL) {
        return HASH_TABLE_ERROR;
    }

    size_t start = hash_int_key(key) % table->capacity;
    size_t first_deleted = table->capacity;

    for (size_t probe = 0; probe < table->capacity; ++probe) {
        size_t index = (start + probe) % table->capacity;
        HashTableEntry *entry = &table->entries[index];

        if (entry->state == HASH_SLOT_OCCUPIED) {
            if (entry->key == key) {
                *slot = index;
                *found = 1;
                return HASH_TABLE_TRUE;
            }
        } else if (entry->state == HASH_SLOT_DELETED) {
            if (first_deleted == table->capacity) {
                first_deleted = index;
            }
        } else {
            *slot = first_deleted != table->capacity ? first_deleted : index;
            *found = 0;
            return HASH_TABLE_TRUE;
        }
    }

    if (first_deleted != table->capacity) {
        *slot = first_deleted;
        *found = 0;
        return HASH_TABLE_TRUE;
    }

    return HASH_TABLE_ERROR;
}

static int hash_table_place_without_resize(HashTable *table, int key, void *value) {
    size_t slot = 0;
    int found = 0;
    int result = hash_table_find_slot(table, key, &slot, &found);
    if (result != HASH_TABLE_TRUE) {
        return result;
    }

    if (found) {
        table->entries[slot].value = value;
        return HASH_TABLE_UPDATED;
    }

    if (table->entries[slot].state == HASH_SLOT_DELETED) {
        table->tombstones--;
    }

    table->entries[slot].key = key;
    table->entries[slot].value = value;
    table->entries[slot].state = HASH_SLOT_OCCUPIED;
    table->size++;
    return HASH_TABLE_INSERTED;
}

static int hash_table_rehash(HashTable *table, size_t new_capacity) {
    if (table == NULL) {
        return HASH_TABLE_ERROR;
    }

    new_capacity = normalize_capacity(new_capacity);
    HashTableEntry *old_entries = table->entries;
    size_t old_capacity = table->capacity;

    HashTableEntry *new_entries = (HashTableEntry *)calloc(new_capacity, sizeof(*new_entries));
    if (new_entries == NULL) {
        return HASH_TABLE_MALLOC_FAILED;
    }

    table->entries = new_entries;
    table->capacity = new_capacity;
    table->size = 0;
    table->tombstones = 0;

    for (size_t i = 0; i < old_capacity; ++i) {
        if (old_entries[i].state == HASH_SLOT_OCCUPIED) {
            int result = hash_table_place_without_resize(table, old_entries[i].key, old_entries[i].value);
            if (result != HASH_TABLE_INSERTED) {
                free(new_entries);
                table->entries = old_entries;
                table->capacity = old_capacity;
                return HASH_TABLE_ERROR;
            }
        }
    }

    free(old_entries);
    return HASH_TABLE_TRUE;
}

static int hash_table_ensure_capacity(HashTable *table) {
    if (table == NULL || table->capacity == 0) {
        return HASH_TABLE_ERROR;
    }

    /*
     * Tombstone-слоты тоже ухудшают пробирование, поэтому учитываем их в load.
     * При превышении порога удваиваем таблицу и одновременно чистим tombstones.
     */
    size_t used_after_insert = table->size + table->tombstones + 1;
    if (used_after_insert * HASH_TABLE_MAX_LOAD_DENOMINATOR <=
        table->capacity * HASH_TABLE_MAX_LOAD_NUMERATOR) {
        return HASH_TABLE_TRUE;
    }

    if (table->capacity > (SIZE_MAX / 2)) {
        return HASH_TABLE_ERROR;
    }

    return hash_table_rehash(table, table->capacity * 2);
}

int hash_table_put(HashTable *table, int key, void *value) {
    if (table == NULL || table->entries == NULL) {
        return HASH_TABLE_ERROR;
    }

    size_t slot = 0;
    int found = 0;
    int result = hash_table_find_slot(table, key, &slot, &found);
    if (result != HASH_TABLE_TRUE) {
        return result;
    }

    if (found) {
        table->entries[slot].value = value;
        return HASH_TABLE_UPDATED;
    }

    result = hash_table_ensure_capacity(table);
    if (result != HASH_TABLE_TRUE) {
        return result;
    }

    return hash_table_place_without_resize(table, key, value);
}

int hash_table_get(const HashTable *table, int key, void **out_value) {
    if (table == NULL || table->entries == NULL) {
        return HASH_TABLE_FALSE;
    }

    size_t slot = 0;
    int found = 0;
    int result = hash_table_find_slot(table, key, &slot, &found);
    if (result != HASH_TABLE_TRUE || !found) {
        return HASH_TABLE_FALSE;
    }

    if (out_value != NULL) {
        *out_value = table->entries[slot].value;
    }
    return HASH_TABLE_TRUE;
}

int hash_table_contains(const HashTable *table, int key) {
    return hash_table_get(table, key, NULL);
}

int hash_table_remove(HashTable *table, int key) {
    if (table == NULL || table->entries == NULL) {
        return HASH_TABLE_FALSE;
    }

    size_t slot = 0;
    int found = 0;
    int result = hash_table_find_slot(table, key, &slot, &found);
    if (result != HASH_TABLE_TRUE || !found) {
        return HASH_TABLE_FALSE;
    }

    table->entries[slot].key = 0;
    table->entries[slot].value = NULL;
    table->entries[slot].state = HASH_SLOT_DELETED;
    table->size--;
    table->tombstones++;
    return HASH_TABLE_REMOVED;
}

void hash_table_clear(HashTable *table) {
    if (table == NULL || table->entries == NULL) {
        return;
    }

    memset(table->entries, 0, table->capacity * sizeof(*table->entries));
    table->size = 0;
    table->tombstones = 0;
}

size_t hash_table_size(const HashTable *table) {
    return table == NULL ? 0 : table->size;
}

size_t hash_table_capacity(const HashTable *table) {
    return table == NULL ? 0 : table->capacity;
}

