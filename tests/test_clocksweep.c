#include "clocksweep.h"

#ifdef NDEBUG
#undef NDEBUG
#endif

#include <assert.h>
#include <stdio.h>

/* Маленький конструктор убирает шум из тестовых сценариев. */
static ClockSweepPage make_page(int index, int number) {
    ClockSweepPage page;
    page.index = index;
    page.data.number = number;
    return page;
}

static void assert_reference_bit(const ClockSweepCache *cache, int index, int expected) {
    int actual = -1;
    assert(clocksweep_reference_bit(cache, index, &actual) == CLOCK_SWEEP_TRUE);
    assert(actual == expected);
}

static void assert_absent(const ClockSweepCache *cache, int index) {
    int ignored_reference_bit = -1;
    assert(clocksweep_contains(cache, index) == CLOCK_SWEEP_FALSE);
    assert(clocksweep_reference_bit(cache, index, &ignored_reference_bit) == CLOCK_SWEEP_FALSE);
}

static void test_create_and_destroy(void) {
    /* Нулевая емкость некорректна: clock hand некуда двигаться. */
    assert(clocksweep_create(0) == NULL);

    ClockSweepCache *cache = clocksweep_create(3);
    assert(cache != NULL);
    assert(clocksweep_capacity(cache) == 3);
    assert(clocksweep_size(cache) == 0);
    assert(clocksweep_hand(cache) == 0);
    assert(clocksweep_frames(cache) != NULL);

    clocksweep_destroy(cache);
}

static void test_insert_fills_frames_and_advances_hand(void) {
    ClockSweepCache *cache = clocksweep_create(3);
    assert(cache != NULL);

    ClockSweepPage one = make_page(1, 10);
    ClockSweepPage two = make_page(2, 20);
    ClockSweepPage three = make_page(3, 30);

    assert(clocksweep_insert(cache, &one) == cache);
    assert(clocksweep_hand(cache) == 1);
    assert(clocksweep_put(cache, &two) == CLOCK_SWEEP_INSERTED);
    assert(clocksweep_hand(cache) == 2);
    assert(clocksweep_put(cache, &three) == CLOCK_SWEEP_INSERTED);
    assert(clocksweep_hand(cache) == 0);
    assert(clocksweep_size(cache) == 3);

    assert_reference_bit(cache, 1, 1);
    assert_reference_bit(cache, 2, 1);
    assert_reference_bit(cache, 3, 1);

    clocksweep_destroy(cache);
}

static void test_get_update_and_contains_reference_bits(void) {
    ClockSweepCache *cache = clocksweep_create(2);
    assert(cache != NULL);

    ClockSweepPage one = make_page(1, 10);
    ClockSweepPage two = make_page(2, 20);
    ClockSweepPage three = make_page(3, 30);
    ClockSweepPage two_updated = make_page(2, 200);
    ClockSweepPage out = make_page(-1, -1);

    assert(clocksweep_put(cache, &one) == CLOCK_SWEEP_INSERTED);
    assert(clocksweep_put(cache, &two) == CLOCK_SWEEP_INSERTED);

    /*
     * Вставка page 3 при полном cache сбросит ref=1 у page 1 и page 2,
     * затем вытеснит page 1. У оставшейся page 2 reference_bit станет 0.
     */
    assert(clocksweep_put(cache, &three) == CLOCK_SWEEP_EVICTED);
    assert_absent(cache, 1);
    assert_reference_bit(cache, 2, 0);
    assert_reference_bit(cache, 3, 1);

    /* contains не является обращением и не должен поднимать reference_bit. */
    assert(clocksweep_contains(cache, 2) == CLOCK_SWEEP_TRUE);
    assert_reference_bit(cache, 2, 0);

    /* get является обращением и выставляет reference_bit в 1. */
    assert(clocksweep_get(cache, 2, &out) == CLOCK_SWEEP_TRUE);
    assert(out.index == 2);
    assert(out.data.number == 20);
    assert_reference_bit(cache, 2, 1);

    /* update также является обращением и сохраняет страницу в cache. */
    assert(clocksweep_put(cache, &two_updated) == CLOCK_SWEEP_UPDATED);
    assert(clocksweep_get(cache, 2, &out) == CLOCK_SWEEP_TRUE);
    assert(out.data.number == 200);
    assert_reference_bit(cache, 2, 1);

    clocksweep_destroy(cache);
}

static void test_second_chance_eviction(void) {
    ClockSweepCache *cache = clocksweep_create(3);
    assert(cache != NULL);

    ClockSweepPage one = make_page(1, 10);
    ClockSweepPage two = make_page(2, 20);
    ClockSweepPage three = make_page(3, 30);
    ClockSweepPage four = make_page(4, 40);
    ClockSweepPage five = make_page(5, 50);

    assert(clocksweep_put(cache, &one) == CLOCK_SWEEP_INSERTED);
    assert(clocksweep_put(cache, &two) == CLOCK_SWEEP_INSERTED);
    assert(clocksweep_put(cache, &three) == CLOCK_SWEEP_INSERTED);

    /*
     * Все три страницы имеют ref=1. Вставка page 4 даст всем второй шанс,
     * сбросит их ref в 0 и затем вытеснит page 1.
     */
    assert(clocksweep_put(cache, &four) == CLOCK_SWEEP_EVICTED);
    assert_absent(cache, 1);
    assert_reference_bit(cache, 2, 0);
    assert_reference_bit(cache, 3, 0);
    assert_reference_bit(cache, 4, 1);
    assert(clocksweep_hand(cache) == 1);

    /*
     * Page 2 получает новый шанс через get. При следующей вставке hand сначала
     * сбросит ref page 2, а вытеснит page 3, потому что у нее ref уже 0.
     */
    assert(clocksweep_get(cache, 2, NULL) == CLOCK_SWEEP_TRUE);
    assert_reference_bit(cache, 2, 1);
    assert(clocksweep_put(cache, &five) == CLOCK_SWEEP_EVICTED);
    assert_absent(cache, 3);
    assert(clocksweep_contains(cache, 2) == CLOCK_SWEEP_TRUE);
    assert(clocksweep_contains(cache, 4) == CLOCK_SWEEP_TRUE);
    assert(clocksweep_contains(cache, 5) == CLOCK_SWEEP_TRUE);

    clocksweep_destroy(cache);
}

static void test_remove_reuses_frame_and_clear(void) {
    ClockSweepCache *cache = clocksweep_create(3);
    assert(cache != NULL);

    ClockSweepPage one = make_page(1, 10);
    ClockSweepPage two = make_page(2, 20);
    ClockSweepPage three = make_page(3, 30);
    ClockSweepPage four = make_page(4, 40);

    assert(clocksweep_put(cache, &one) == CLOCK_SWEEP_INSERTED);
    assert(clocksweep_put(cache, &two) == CLOCK_SWEEP_INSERTED);
    assert(clocksweep_put(cache, &three) == CLOCK_SWEEP_INSERTED);

    assert(clocksweep_remove(cache, 2) == CLOCK_SWEEP_TRUE);
    assert_absent(cache, 2);
    assert(clocksweep_size(cache) == 2);

    /*
     * remove возвращает hand на освобожденный frame, поэтому следующая вставка
     * без вытеснения должна занять именно его.
     */
    assert(clocksweep_hand(cache) == 1);
    assert(clocksweep_put(cache, &four) == CLOCK_SWEEP_INSERTED);
    assert(clocksweep_contains(cache, 4) == CLOCK_SWEEP_TRUE);
    assert(clocksweep_size(cache) == 3);

    assert(clocksweep_remove(cache, 42) == CLOCK_SWEEP_FALSE);

    clocksweep_clear(cache);
    assert(clocksweep_size(cache) == 0);
    assert(clocksweep_hand(cache) == 0);
    assert_absent(cache, 1);
    assert_absent(cache, 3);
    assert_absent(cache, 4);

    clocksweep_destroy(cache);
}

static void test_capacity_one_and_error_paths(void) {
    ClockSweepPage one = make_page(1, 10);
    ClockSweepPage two = make_page(2, 20);
    int reference_bit = -1;

    assert(clocksweep_put(NULL, &one) == CLOCK_SWEEP_ERROR);
    assert(clocksweep_insert(NULL, &one) == NULL);
    assert(clocksweep_get(NULL, 1, NULL) == CLOCK_SWEEP_FALSE);
    assert(clocksweep_remove(NULL, 1) == CLOCK_SWEEP_FALSE);
    assert(clocksweep_reference_bit(NULL, 1, &reference_bit) == CLOCK_SWEEP_FALSE);

    ClockSweepCache *cache = clocksweep_create(1);
    assert(cache != NULL);

    assert(clocksweep_put(cache, NULL) == CLOCK_SWEEP_ERROR);
    assert(clocksweep_reference_bit(cache, 1, NULL) == CLOCK_SWEEP_FALSE);
    assert(clocksweep_put(cache, &one) == CLOCK_SWEEP_INSERTED);
    assert(clocksweep_put(cache, &two) == CLOCK_SWEEP_EVICTED);
    assert_absent(cache, 1);
    assert(clocksweep_contains(cache, 2) == CLOCK_SWEEP_TRUE);
    assert_reference_bit(cache, 2, 1);

    clocksweep_destroy(cache);
}

int main(void) {
    test_create_and_destroy();
    test_insert_fills_frames_and_advances_hand();
    test_get_update_and_contains_reference_bits();
    test_second_chance_eviction();
    test_remove_reuses_frame_and_clear();
    test_capacity_one_and_error_paths();

    printf("Clock Sweep tests passed\n");
    return 0;
}
