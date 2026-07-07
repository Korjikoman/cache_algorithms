#include "lru.h"
#ifdef NDEBUG
#undef NDEBUG
#endif

#include <assert.h>
#include <stdio.h>

/* Удобный конструктор тестовой страницы: index является ключом cache. */
static Page make_page(int index, int number) {
    Page page;
    page.index = index;
    page.data.number = number;
    return page;
}

/*
 * Проверяет точный порядок cache от самой свежей страницы к самой старой.
 * Для LRU это ключевая инварианта: именно последний элемент будет вытеснен.
 */
static void assert_order(const Memory_Unit *mem, const int *expected_indexes, size_t expected_size) {
    assert(mem != NULL);
    assert(lru_size(mem) == expected_size);

    const Page *pages = lru_pages(mem);
    assert(pages != NULL || expected_size == 0);

    for (size_t i = 0; i < expected_size; ++i) {
        assert(pages[i].index == expected_indexes[i]);
    }
}

static void test_create_and_destroy(void) {
    /* Нулевая емкость не имеет смысла: такой cache не сможет принять страницу. */
    assert(lru_create(0) == NULL);

    Memory_Unit *mem = lru_create(3);
    assert(mem != NULL);
    assert(lru_capacity(mem) == 3);
    assert(lru_size(mem) == 0);
    assert(lru_pages(mem) != NULL);

    lru_destroy(mem);
}

static void test_insert_fills_cache_in_mru_order(void) {
    Memory_Unit *mem = lru_create(3);
    assert(mem != NULL);

    Page one = make_page(1, 10);
    Page two = make_page(2, 20);
    Page three = make_page(3, 30);

    assert(lru_insert(mem, &one) == mem);
    assert(lru_put(mem, &two) == LRU_INSERTED);
    assert(lru_put(mem, &three) == LRU_INSERTED);

    const int expected[] = {3, 2, 1};
    assert_order(mem, expected, 3);

    lru_destroy(mem);
}

static void test_existing_page_is_updated_and_promoted(void) {
    Memory_Unit *mem = lru_create(3);
    assert(mem != NULL);

    Page one = make_page(1, 10);
    Page two = make_page(2, 20);
    Page three = make_page(3, 30);
    Page two_updated = make_page(2, 200);

    assert(lru_put(mem, &one) == LRU_INSERTED);
    assert(lru_put(mem, &two) == LRU_INSERTED);
    assert(lru_put(mem, &three) == LRU_INSERTED);
    assert(lru_put(mem, &two_updated) == LRU_UPDATED);

    const int expected[] = {2, 3, 1};
    assert_order(mem, expected, 3);
    assert(lru_pages(mem)[0].data.number == 200);

    lru_destroy(mem);
}

static void test_get_promotes_page_and_miss_keeps_order(void) {
    Memory_Unit *mem = lru_create(3);
    assert(mem != NULL);

    Page one = make_page(1, 10);
    Page two = make_page(2, 20);
    Page three = make_page(3, 30);
    Page out = make_page(-1, -1);

    assert(lru_put(mem, &one) == LRU_INSERTED);
    assert(lru_put(mem, &two) == LRU_INSERTED);
    assert(lru_put(mem, &three) == LRU_INSERTED);

    assert(lru_get(mem, 1, &out) == LRU_TRUE);
    assert(out.index == 1);
    assert(out.data.number == 10);

    const int after_hit[] = {1, 3, 2};
    assert_order(mem, after_hit, 3);

    assert(lru_get(mem, 99, &out) == LRU_FALSE);
    assert_order(mem, after_hit, 3);

    lru_destroy(mem);
}

static void test_eviction_removes_least_recently_used_page(void) {
    Memory_Unit *mem = lru_create(3);
    assert(mem != NULL);

    Page one = make_page(1, 10);
    Page two = make_page(2, 20);
    Page three = make_page(3, 30);
    Page four = make_page(4, 40);

    assert(lru_put(mem, &one) == LRU_INSERTED);
    assert(lru_put(mem, &two) == LRU_INSERTED);
    assert(lru_put(mem, &three) == LRU_INSERTED);
    assert(lru_get(mem, 1, NULL) == LRU_TRUE);
    assert(lru_put(mem, &four) == LRU_EVICTED);

    const int expected[] = {4, 1, 3};
    assert_order(mem, expected, 3);
    assert(lru_contains(mem, 2) == LRU_FALSE);
    assert(lru_contains(mem, 4) == LRU_TRUE);

    lru_destroy(mem);
}

static void test_remove_middle_head_tail_and_clear(void) {
    Memory_Unit *mem = lru_create(4);
    assert(mem != NULL);

    Page one = make_page(1, 10);
    Page two = make_page(2, 20);
    Page three = make_page(3, 30);
    Page four = make_page(4, 40);

    assert(lru_put(mem, &one) == LRU_INSERTED);
    assert(lru_put(mem, &two) == LRU_INSERTED);
    assert(lru_put(mem, &three) == LRU_INSERTED);
    assert(lru_put(mem, &four) == LRU_INSERTED);

    assert(lru_remove(mem, 3) == LRU_TRUE);
    const int after_middle[] = {4, 2, 1};
    assert_order(mem, after_middle, 3);

    assert(lru_remove(mem, 4) == LRU_TRUE);
    const int after_head[] = {2, 1};
    assert_order(mem, after_head, 2);

    assert(lru_remove(mem, 1) == LRU_TRUE);
    const int after_tail[] = {2};
    assert_order(mem, after_tail, 1);

    assert(lru_remove(mem, 42) == LRU_FALSE);

    lru_clear(mem);
    assert(lru_size(mem) == 0);
    assert(lru_contains(mem, 2) == LRU_FALSE);

    lru_destroy(mem);
}

static void test_capacity_one_always_keeps_only_mru(void) {
    Memory_Unit *mem = lru_create(1);
    assert(mem != NULL);

    Page one = make_page(1, 10);
    Page two = make_page(2, 20);

    assert(lru_put(mem, &one) == LRU_INSERTED);
    assert(lru_put(mem, &two) == LRU_EVICTED);

    const int expected[] = {2};
    assert_order(mem, expected, 1);
    assert(lru_contains(mem, 1) == LRU_FALSE);
    assert(lru_contains(mem, 2) == LRU_TRUE);

    lru_destroy(mem);
}

static void test_replace_pages_and_error_paths(void) {
    Page left = make_page(1, 10);
    Page right = make_page(2, 20);

    assert(lru_replace_pages(&left, &right) == LRU_TRUE);
    assert(left.index == 2);
    assert(left.data.number == 20);
    assert(right.index == 1);
    assert(right.data.number == 10);

    assert(lru_replace_pages(NULL, &right) == LRU_ERROR);
    assert(lru_put(NULL, &right) == LRU_ERROR);
    assert(lru_insert(NULL, &right) == NULL);
}

int main(void) {
    test_create_and_destroy();
    test_insert_fills_cache_in_mru_order();
    test_existing_page_is_updated_and_promoted();
    test_get_promotes_page_and_miss_keeps_order();
    test_eviction_removes_least_recently_used_page();
    test_remove_middle_head_tail_and_clear();
    test_capacity_one_always_keeps_only_mru();
    test_replace_pages_and_error_paths();

    printf("LRU tests passed\n");
    return 0;
}
