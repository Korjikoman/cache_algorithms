#include "nfu.h"

#ifdef NDEBUG
#undef NDEBUG
#endif

#include <assert.h>
#include <stdio.h>

/* Удобный конструктор тестовой страницы: index является ключом cache. */
static NFUPage make_page(int index, int number) {
    NFUPage page;
    page.index = index;
    page.data.number = number;
    return page;
}

/* Частота - главная инварианта NFU, поэтому тесты часто проверяют ее явно. */
static void assert_frequency(const NFUCache *cache, int index, size_t expected_frequency) {
    size_t actual_frequency = 0;
    assert(nfu_frequency(cache, index, &actual_frequency) == NFU_TRUE);
    assert(actual_frequency == expected_frequency);
}

static void assert_absent(const NFUCache *cache, int index) {
    size_t ignored_frequency = 0;
    assert(nfu_contains(cache, index) == NFU_FALSE);
    assert(nfu_frequency(cache, index, &ignored_frequency) == NFU_FALSE);
}

static void test_create_and_destroy(void) {
    /* Cache с нулевой емкостью не сможет хранить ни одной страницы. */
    assert(nfu_create(0) == NULL);

    NFUCache *cache = nfu_create(3);
    assert(cache != NULL);
    assert(nfu_capacity(cache) == 3);
    assert(nfu_size(cache) == 0);
    assert(nfu_entries(cache) != NULL);

    nfu_destroy(cache);
}

static void test_insert_sets_initial_frequency_to_one(void) {
    NFUCache *cache = nfu_create(3);
    assert(cache != NULL);

    NFUPage one = make_page(1, 10);
    NFUPage two = make_page(2, 20);

    assert(nfu_insert(cache, &one) == cache);
    assert(nfu_put(cache, &two) == NFU_INSERTED);
    assert(nfu_size(cache) == 2);
    assert_frequency(cache, 1, 1);
    assert_frequency(cache, 2, 1);

    nfu_destroy(cache);
}

static void test_get_and_update_increment_frequency(void) {
    NFUCache *cache = nfu_create(3);
    assert(cache != NULL);

    NFUPage one = make_page(1, 10);
    NFUPage one_updated = make_page(1, 100);
    NFUPage out = make_page(-1, -1);

    assert(nfu_put(cache, &one) == NFU_INSERTED);
    assert(nfu_get(cache, 1, &out) == NFU_TRUE);
    assert(out.index == 1);
    assert(out.data.number == 10);
    assert_frequency(cache, 1, 2);

    assert(nfu_put(cache, &one_updated) == NFU_UPDATED);
    assert_frequency(cache, 1, 3);
    assert(nfu_get(cache, 1, &out) == NFU_TRUE);
    assert(out.data.number == 100);
    assert_frequency(cache, 1, 4);

    nfu_destroy(cache);
}

static void test_contains_does_not_increment_frequency(void) {
    NFUCache *cache = nfu_create(2);
    assert(cache != NULL);

    NFUPage one = make_page(1, 10);
    assert(nfu_put(cache, &one) == NFU_INSERTED);
    assert(nfu_contains(cache, 1) == NFU_TRUE);
    assert(nfu_contains(cache, 1) == NFU_TRUE);
    assert_frequency(cache, 1, 1);

    nfu_destroy(cache);
}

static void test_eviction_removes_lowest_frequency_page(void) {
    NFUCache *cache = nfu_create(3);
    assert(cache != NULL);

    NFUPage one = make_page(1, 10);
    NFUPage two = make_page(2, 20);
    NFUPage three = make_page(3, 30);
    NFUPage four = make_page(4, 40);

    assert(nfu_put(cache, &one) == NFU_INSERTED);
    assert(nfu_put(cache, &two) == NFU_INSERTED);
    assert(nfu_put(cache, &three) == NFU_INSERTED);
    assert(nfu_get(cache, 1, NULL) == NFU_TRUE);
    assert(nfu_get(cache, 1, NULL) == NFU_TRUE);
    assert(nfu_get(cache, 2, NULL) == NFU_TRUE);

    /*
     * Частоты перед вставкой 4:
     *   page 1 -> 3;
     *   page 2 -> 2;
     *   page 3 -> 1.
     * Поэтому вытесняться должна page 3.
     */
    assert(nfu_put(cache, &four) == NFU_EVICTED);
    assert_absent(cache, 3);
    assert(nfu_contains(cache, 1) == NFU_TRUE);
    assert(nfu_contains(cache, 2) == NFU_TRUE);
    assert(nfu_contains(cache, 4) == NFU_TRUE);
    assert_frequency(cache, 4, 1);

    nfu_destroy(cache);
}

static void test_eviction_tie_breaker_removes_oldest_page(void) {
    NFUCache *cache = nfu_create(2);
    assert(cache != NULL);

    NFUPage one = make_page(1, 10);
    NFUPage two = make_page(2, 20);
    NFUPage three = make_page(3, 30);

    assert(nfu_put(cache, &one) == NFU_INSERTED);
    assert(nfu_put(cache, &two) == NFU_INSERTED);

    /*
     * У page 1 и page 2 одинаковая частота 1. В tie-breaker побеждает
     * старость: page 1 была добавлена раньше, значит она вытесняется.
     */
    assert(nfu_put(cache, &three) == NFU_EVICTED);
    assert_absent(cache, 1);
    assert(nfu_contains(cache, 2) == NFU_TRUE);
    assert(nfu_contains(cache, 3) == NFU_TRUE);

    nfu_destroy(cache);
}

static void test_remove_and_clear(void) {
    NFUCache *cache = nfu_create(3);
    assert(cache != NULL);

    NFUPage one = make_page(1, 10);
    NFUPage two = make_page(2, 20);
    NFUPage three = make_page(3, 30);

    assert(nfu_put(cache, &one) == NFU_INSERTED);
    assert(nfu_put(cache, &two) == NFU_INSERTED);
    assert(nfu_put(cache, &three) == NFU_INSERTED);

    assert(nfu_remove(cache, 2) == NFU_TRUE);
    assert_absent(cache, 2);
    assert(nfu_size(cache) == 2);
    assert(nfu_remove(cache, 2) == NFU_FALSE);

    nfu_clear(cache);
    assert(nfu_size(cache) == 0);
    assert_absent(cache, 1);
    assert_absent(cache, 3);

    nfu_destroy(cache);
}

static void test_capacity_one_keeps_only_best_new_page(void) {
    NFUCache *cache = nfu_create(1);
    assert(cache != NULL);

    NFUPage one = make_page(1, 10);
    NFUPage two = make_page(2, 20);

    assert(nfu_put(cache, &one) == NFU_INSERTED);
    assert(nfu_get(cache, 1, NULL) == NFU_TRUE);
    assert_frequency(cache, 1, 2);

    /*
     * При capacity=1 любая новая страница вынужденно вытесняет единственную
     * существующую, даже если у старой страницы была высокая частота.
     */
    assert(nfu_put(cache, &two) == NFU_EVICTED);
    assert_absent(cache, 1);
    assert(nfu_contains(cache, 2) == NFU_TRUE);
    assert_frequency(cache, 2, 1);

    nfu_destroy(cache);
}

static void test_error_paths(void) {
    NFUPage page = make_page(1, 10);
    size_t frequency = 0;

    assert(nfu_put(NULL, &page) == NFU_ERROR);
    assert(nfu_insert(NULL, &page) == NULL);
    assert(nfu_get(NULL, 1, NULL) == NFU_FALSE);
    assert(nfu_remove(NULL, 1) == NFU_FALSE);
    assert(nfu_frequency(NULL, 1, &frequency) == NFU_FALSE);

    NFUCache *cache = nfu_create(1);
    assert(cache != NULL);
    assert(nfu_put(cache, NULL) == NFU_ERROR);
    assert(nfu_frequency(cache, 1, NULL) == NFU_FALSE);
    nfu_destroy(cache);
}

int main(void) {
    test_create_and_destroy();
    test_insert_sets_initial_frequency_to_one();
    test_get_and_update_increment_frequency();
    test_contains_does_not_increment_frequency();
    test_eviction_removes_lowest_frequency_page();
    test_eviction_tie_breaker_removes_oldest_page();
    test_remove_and_clear();
    test_capacity_one_keeps_only_best_new_page();
    test_error_paths();

    printf("NFU tests passed\n");
    return 0;
}
