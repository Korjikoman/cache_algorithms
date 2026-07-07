#include "round-robin.h"

#ifdef NDEBUG
#undef NDEBUG
#endif

#include <assert.h>
#include <stdio.h>

/* Тестовая страница создается одной строкой, чтобы сценарии читались как шаги алгоритма. */
static RRPage make_page(int index, int number) {
    RRPage page;
    page.index = index;
    page.data.number = number;
    return page;
}

/*
 * Round Robin хранит страницы в плотной части массива [0, size).
 * Проверяем именно позиции, потому что hand вытесняет страницу по позиции.
 */
static void assert_pages(const RoundRobinCache *cache, const int *expected_indexes, size_t expected_size) {
    assert(cache != NULL);
    assert(rr_size(cache) == expected_size);

    const RRPage *pages = rr_pages(cache);
    assert(pages != NULL || expected_size == 0);

    for (size_t i = 0; i < expected_size; ++i) {
        assert(pages[i].index == expected_indexes[i]);
    }
}

static void test_create_and_destroy(void) {
    /* Нулевая емкость не подходит: hand не сможет выбрать позицию вытеснения. */
    assert(rr_create(0) == NULL);

    RoundRobinCache *cache = rr_create(3);
    assert(cache != NULL);
    assert(rr_capacity(cache) == 3);
    assert(rr_size(cache) == 0);
    assert(rr_hand_position(cache) == 0);
    assert(rr_pages(cache) != NULL);

    rr_destroy(cache);
}

static void test_insert_fills_array_without_moving_hand(void) {
    RoundRobinCache *cache = rr_create(3);
    assert(cache != NULL);

    RRPage one = make_page(1, 10);
    RRPage two = make_page(2, 20);
    RRPage three = make_page(3, 30);

    assert(rr_insert(cache, &one) == cache);
    assert(rr_put(cache, &two) == RR_INSERTED);
    assert(rr_put(cache, &three) == RR_INSERTED);

    const int expected[] = {1, 2, 3};
    assert_pages(cache, expected, 3);
    assert(rr_hand_position(cache) == 0);

    rr_destroy(cache);
}

static void test_update_and_get_do_not_move_hand(void) {
    RoundRobinCache *cache = rr_create(2);
    assert(cache != NULL);

    RRPage one = make_page(1, 10);
    RRPage two = make_page(2, 20);
    RRPage one_updated = make_page(1, 100);
    RRPage out = make_page(-1, -1);

    assert(rr_put(cache, &one) == RR_INSERTED);
    assert(rr_put(cache, &two) == RR_INSERTED);
    assert(rr_hand_position(cache) == 0);

    /*
     * В Round Robin обращение не дает странице преимущества.
     * Поэтому update/get не двигают hand и не меняют порядок обхода.
     */
    assert(rr_put(cache, &one_updated) == RR_UPDATED);
    assert(rr_get(cache, 1, &out) == RR_TRUE);
    assert(out.index == 1);
    assert(out.data.number == 100);
    assert(rr_hand_position(cache) == 0);

    const int expected[] = {1, 2};
    assert_pages(cache, expected, 2);

    rr_destroy(cache);
}

static void test_eviction_moves_hand_around_ring(void) {
    RoundRobinCache *cache = rr_create(3);
    assert(cache != NULL);

    RRPage one = make_page(1, 10);
    RRPage two = make_page(2, 20);
    RRPage three = make_page(3, 30);
    RRPage four = make_page(4, 40);
    RRPage five = make_page(5, 50);

    assert(rr_put(cache, &one) == RR_INSERTED);
    assert(rr_put(cache, &two) == RR_INSERTED);
    assert(rr_put(cache, &three) == RR_INSERTED);

    /*
     * Первое вытеснение берет позицию 0, затем hand переходит на позицию 1.
     */
    assert(rr_put(cache, &four) == RR_EVICTED);
    assert(rr_contains(cache, 1) == RR_FALSE);
    assert(rr_contains(cache, 4) == RR_TRUE);
    assert(rr_hand_position(cache) == 1);

    const int after_four[] = {4, 2, 3};
    assert_pages(cache, after_four, 3);

    /*
     * Следующее вытеснение берет позицию 1, поэтому удаляется page 2.
     */
    assert(rr_put(cache, &five) == RR_EVICTED);
    assert(rr_contains(cache, 2) == RR_FALSE);
    assert(rr_contains(cache, 5) == RR_TRUE);
    assert(rr_hand_position(cache) == 2);

    const int after_five[] = {4, 5, 3};
    assert_pages(cache, after_five, 3);

    rr_destroy(cache);
}

static void test_remove_keeps_array_dense_and_clear_resets_hand(void) {
    RoundRobinCache *cache = rr_create(4);
    assert(cache != NULL);

    RRPage one = make_page(1, 10);
    RRPage two = make_page(2, 20);
    RRPage three = make_page(3, 30);
    RRPage four = make_page(4, 40);

    assert(rr_put(cache, &one) == RR_INSERTED);
    assert(rr_put(cache, &two) == RR_INSERTED);
    assert(rr_put(cache, &three) == RR_INSERTED);
    assert(rr_put(cache, &four) == RR_INSERTED);

    /*
     * Удаление делается за O(1): последняя страница переезжает в освободившуюся
     * позицию, а hash table получает новый указатель на эту страницу.
     */
    assert(rr_remove(cache, 2) == RR_TRUE);
    assert(rr_contains(cache, 2) == RR_FALSE);
    assert(rr_contains(cache, 4) == RR_TRUE);

    const int after_remove[] = {1, 4, 3};
    assert_pages(cache, after_remove, 3);

    assert(rr_remove(cache, 42) == RR_FALSE);

    rr_clear(cache);
    assert(rr_size(cache) == 0);
    assert(rr_hand_position(cache) == 0);
    assert(rr_contains(cache, 1) == RR_FALSE);
    assert(rr_contains(cache, 3) == RR_FALSE);
    assert(rr_contains(cache, 4) == RR_FALSE);

    rr_destroy(cache);
}

static void test_capacity_one_and_error_paths(void) {
    RRPage one = make_page(1, 10);
    RRPage two = make_page(2, 20);

    assert(rr_put(NULL, &one) == RR_ERROR);
    assert(rr_insert(NULL, &one) == NULL);
    assert(rr_get(NULL, 1, NULL) == RR_FALSE);
    assert(rr_remove(NULL, 1) == RR_FALSE);

    RoundRobinCache *cache = rr_create(1);
    assert(cache != NULL);

    assert(rr_put(cache, NULL) == RR_ERROR);
    assert(rr_put(cache, &one) == RR_INSERTED);
    assert(rr_put(cache, &two) == RR_EVICTED);
    assert(rr_contains(cache, 1) == RR_FALSE);
    assert(rr_contains(cache, 2) == RR_TRUE);
    assert(rr_hand_position(cache) == 0);

    rr_destroy(cache);
}

int main(void) {
    test_create_and_destroy();
    test_insert_fills_array_without_moving_hand();
    test_update_and_get_do_not_move_hand();
    test_eviction_moves_hand_around_ring();
    test_remove_keeps_array_dense_and_clear_resets_hand();
    test_capacity_one_and_error_paths();

    printf("Round Robin tests passed\n");
    return 0;
}
