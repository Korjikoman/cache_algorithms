#include "helpers/set/set.h"

#ifdef NDEBUG
#undef NDEBUG
#endif

#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void assert_set_has(Set *set, const char *value) {
    assert(set_contains_str(set, value) == SET_TRUE);
}

static void assert_set_lacks(Set *set, const char *value) {
    assert(set_contains_str(set, value) == SET_FALSE);
}

/* set_to_array возвращает строки в порядке бакетов, поэтому проверяем без сортировки. */
static int array_has(char **array, uint64_t size, const char *value) {
    for (uint64_t i = 0; i < size; ++i) {
        if (strcmp(array[i], value) == 0) {
            return 1;
        }
    }

    return 0;
}

static void free_string_array(char **array, uint64_t size) {
    for (uint64_t i = 0; i < size; ++i) {
        free(array[i]);
    }
    free(array);
}

/*
 * Для проверки удаления в цепочке пробирования находим две разные строки,
 * которые попадают в один начальный бакет при текущей capacity.
 */
static void find_collision_pair(size_t capacity, char *left, size_t left_size, char *right, size_t right_size) {
    for (int i = 0; i < 10000; ++i) {
        snprintf(left, left_size, "collision-%d", i);
        size_t left_bucket = (size_t)(hashFunc(left, strlen(left)) % capacity);

        for (int j = i + 1; j < 10000; ++j) {
            snprintf(right, right_size, "collision-%d", j);
            size_t right_bucket = (size_t)(hashFunc(right, strlen(right)) % capacity);

            if (left_bucket == right_bucket) {
                return;
            }
        }
    }

    assert(0 && "collision pair was not found");
}

static void test_add_contains_duplicate_and_remove(void) {
    Set *set = set_create(2);
    assert(set != NULL);
    assert(set_size(set) == 0);

    assert(set_add_str(set, "alpha") == SET_TRUE);
    assert(set_add(set, "beta") == SET_TRUE);
    assert(set_add_str(set, "alpha") == SET_ALREADY_PRESENT);
    assert(set_size(set) == 2);

    assert_set_has(set, "alpha");
    assert_set_has(set, "beta");
    assert_set_lacks(set, "gamma");

    assert(set_remove_str(set, "alpha") == SET_TRUE);
    assert(set_remove_str(set, "alpha") == SET_FALSE);
    assert_set_lacks(set, "alpha");
    assert_set_has(set, "beta");
    assert(set_size(set) == 1);

    set_destroy(set);
}

static void test_remove_repairs_collision_cluster(void) {
    Set *set = set_create(8);
    assert(set != NULL);

    char left[32];
    char right[32];
    find_collision_pair(set->capacity, left, sizeof(left), right, sizeof(right));

    assert(set_add_str(set, left) == SET_TRUE);
    assert(set_add_str(set, right) == SET_TRUE);

    assert(set_remove_str(set, left) == SET_TRUE);
    assert_set_lacks(set, left);
    assert_set_has(set, right);

    set_destroy(set);
}

static void test_resize_keeps_all_values(void) {
    Set *set = set_create(1);
    assert(set != NULL);

    char value[32];
    for (int i = 0; i < 200; ++i) {
        snprintf(value, sizeof(value), "key-%d", i);
        assert(set_add_str(set, value) == SET_TRUE);
    }

    assert(set_size(set) == 200);

    for (int i = 0; i < 200; ++i) {
        snprintf(value, sizeof(value), "key-%d", i);
        assert_set_has(set, value);
    }

    set_destroy(set);
}

static void fill_abc(Set *set) {
    assert(set_add_str(set, "a") == SET_TRUE);
    assert(set_add_str(set, "b") == SET_TRUE);
    assert(set_add_str(set, "c") == SET_TRUE);
}

static void fill_bcd(Set *set) {
    assert(set_add_str(set, "b") == SET_TRUE);
    assert(set_add_str(set, "c") == SET_TRUE);
    assert(set_add_str(set, "d") == SET_TRUE);
}

static void test_set_operations(void) {
    Set *a = set_create(2);
    Set *b = set_create(2);
    Set *res = set_create(1);
    assert(a != NULL && b != NULL && res != NULL);

    fill_abc(a);
    fill_bcd(b);

    assert(set_union(res, a, b) == SET_TRUE);
    assert(set_size(res) == 4);
    assert_set_has(res, "a");
    assert_set_has(res, "b");
    assert_set_has(res, "c");
    assert_set_has(res, "d");

    assert(set_clear(res) == SET_TRUE);
    assert(set_intersection(res, a, b) == SET_TRUE);
    assert(set_size(res) == 2);
    assert_set_has(res, "b");
    assert_set_has(res, "c");
    assert_set_lacks(res, "a");
    assert_set_lacks(res, "d");

    assert(set_clear(res) == SET_TRUE);
    assert(set_difference(res, a, b) == SET_TRUE);
    assert(set_size(res) == 1);
    assert_set_has(res, "a");

    assert(set_clear(res) == SET_TRUE);
    assert(set_symmetric_difference(res, a, b) == SET_TRUE);
    assert(set_size(res) == 2);
    assert_set_has(res, "a");
    assert_set_has(res, "d");

    assert(set_clear(res) == SET_TRUE);
    assert(set_add_str(res, "a") == SET_TRUE);
    assert(set_add_str(res, "b") == SET_TRUE);
    assert(set_is_subset(res, a) == SET_TRUE);
    assert(set_is_subset_strict(res, a) == SET_TRUE);
    assert(set_is_superset(a, res) == SET_TRUE);
    assert(set_cmp(a, b) == SET_UNEQUAL);

    set_destroy(res);
    set_destroy(b);
    set_destroy(a);
}

static void test_to_array_and_clear(void) {
    Set *set = set_create(2);
    assert(set != NULL);

    assert(set_add_str(set, "red") == SET_TRUE);
    assert(set_add_str(set, "green") == SET_TRUE);

    uint64_t size = 0;
    char **array = set_to_array(set, &size);
    assert(array != NULL);
    assert(size == 2);
    assert(array_has(array, size, "red"));
    assert(array_has(array, size, "green"));
    free_string_array(array, size);

    assert(set_clear(set) == SET_TRUE);
    assert(set_size(set) == 0);
    assert_set_lacks(set, "red");
    assert_set_lacks(set, "green");

    set_destroy(set);
}

int main(void) {
    test_add_contains_duplicate_and_remove();
    test_remove_repairs_collision_cluster();
    test_resize_keeps_all_values();
    test_set_operations();
    test_to_array_and_clear();

    printf("Set tests passed\n");
    return 0;
}
