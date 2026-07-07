#include "helpers/hash_table/hash_table.h"

#ifdef NDEBUG
#undef NDEBUG
#endif

#include <assert.h>
#include <stdio.h>

static void test_create_and_destroy(void) {
    /* Даже при маленькой запрошенной емкости таблица нормализует capacity. */
    HashTable *table = hash_table_create(1);
    assert(table != NULL);
    assert(hash_table_capacity(table) >= 8);
    assert(hash_table_size(table) == 0);

    hash_table_destroy(table);
}

static void test_put_get_update_and_contains(void) {
    HashTable *table = hash_table_create(2);
    assert(table != NULL);

    int first = 10;
    int second = 20;
    int updated = 200;
    void *value = NULL;

    assert(hash_table_put(table, 1, &first) == HASH_TABLE_INSERTED);
    assert(hash_table_put(table, -2, &second) == HASH_TABLE_INSERTED);
    assert(hash_table_size(table) == 2);

    assert(hash_table_get(table, 1, &value) == HASH_TABLE_TRUE);
    assert(value == &first);
    assert(hash_table_get(table, -2, &value) == HASH_TABLE_TRUE);
    assert(value == &second);
    assert(hash_table_contains(table, 99) == HASH_TABLE_FALSE);

    /*
     * Повторная вставка того же ключа не увеличивает size, а только заменяет
     * указатель value.
     */
    assert(hash_table_put(table, 1, &updated) == HASH_TABLE_UPDATED);
    assert(hash_table_size(table) == 2);
    assert(hash_table_get(table, 1, &value) == HASH_TABLE_TRUE);
    assert(value == &updated);

    hash_table_destroy(table);
}

static void test_resize_keeps_all_values(void) {
    HashTable *table = hash_table_create(1);
    assert(table != NULL);

    int values[300];
    for (int i = 0; i < 300; ++i) {
        values[i] = i * 10;
        assert(hash_table_put(table, i - 150, &values[i]) == HASH_TABLE_INSERTED);
    }

    assert(hash_table_size(table) == 300);

    for (int i = 0; i < 300; ++i) {
        void *value = NULL;
        assert(hash_table_get(table, i - 150, &value) == HASH_TABLE_TRUE);
        assert(value == &values[i]);
    }

    hash_table_destroy(table);
}

static void test_remove_tombstones_and_reuse_slots(void) {
    HashTable *table = hash_table_create(4);
    assert(table != NULL);

    int values[120];
    for (int i = 0; i < 120; ++i) {
        values[i] = i;
        assert(hash_table_put(table, i, &values[i]) == HASH_TABLE_INSERTED);
    }

    /*
     * Удаление оставляет tombstone, потому что элементы дальше в цепочке
     * пробирования должны оставаться достижимыми.
     */
    for (int i = 0; i < 120; i += 3) {
        assert(hash_table_remove(table, i) == HASH_TABLE_REMOVED);
        assert(hash_table_contains(table, i) == HASH_TABLE_FALSE);
    }

    for (int i = 0; i < 120; ++i) {
        if (i % 3 != 0) {
            void *value = NULL;
            assert(hash_table_get(table, i, &value) == HASH_TABLE_TRUE);
            assert(value == &values[i]);
        }
    }

    for (int i = 0; i < 40; ++i) {
        values[i] = 1000 + i;
        assert(hash_table_put(table, 1000 + i, &values[i]) == HASH_TABLE_INSERTED);
    }

    assert(hash_table_remove(table, 777777) == HASH_TABLE_FALSE);
    hash_table_destroy(table);
}

static void test_clear_and_error_paths(void) {
    HashTable *table = hash_table_create(2);
    assert(table != NULL);

    int value = 42;
    void *out = NULL;

    assert(hash_table_put(table, 1, &value) == HASH_TABLE_INSERTED);
    hash_table_clear(table);
    assert(hash_table_size(table) == 0);
    assert(hash_table_get(table, 1, &out) == HASH_TABLE_FALSE);

    assert(hash_table_put(NULL, 1, &value) == HASH_TABLE_ERROR);
    assert(hash_table_get(NULL, 1, &out) == HASH_TABLE_FALSE);
    assert(hash_table_contains(NULL, 1) == HASH_TABLE_FALSE);
    assert(hash_table_remove(NULL, 1) == HASH_TABLE_FALSE);

    hash_table_destroy(table);
}

int main(void) {
    test_create_and_destroy();
    test_put_get_update_and_contains();
    test_resize_keeps_all_values();
    test_remove_tombstones_and_reuse_slots();
    test_clear_and_error_paths();

    printf("Hash table tests passed\n");
    return 0;
}
