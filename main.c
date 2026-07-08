#include "clocksweep.h"
#include "lru.h"
#include "nfu.h"
#include "round-robin.h"

#include <stdio.h>

/*
 * Небольшая демонстрация,
 * которая прогоняет похожие сценарии через каждый cache и печатает состояние
 * после каждой операции.
 */
static Page make_lru_page(int index, int number) {
    Page page;
    page.index = index;
    page.data.number = number;
    return page;
}

static NFUPage make_nfu_page(int index, int number) {
    NFUPage page;
    page.index = index;
    page.data.number = number;
    return page;
}

static ClockSweepPage make_clock_page(int index, int number) {
    ClockSweepPage page;
    page.index = index;
    page.data.number = number;
    return page;
}

static RRPage make_rr_page(int index, int number) {
    RRPage page;
    page.index = index;
    page.data.number = number;
    return page;
}

static void print_rule(const char *title) {
    printf("\n==== %s ====\n", title);
}

static void print_lru_visual(const Memory_Unit *cache, const char *operation) {
    const Page *pages = lru_pages(cache);

    /*
     * lru_pages() возвращает snapshot в порядке MRU -> LRU, поэтому вывод
     * напрямую показывает, какая страница будет вытеснена последней стрелкой.
     */
    printf("%-18s | MRU ", operation);
    for (size_t i = 0; i < lru_size(cache); ++i) {
        printf("-> [p%d:%d] ", pages[i].index, pages[i].data.number);
    }
    printf("-> LRU\n");
}

static void print_nfu_visual(const NFUCache *cache, const char *operation) {
    const NFUEntry *entries = nfu_entries(cache);

    /*
     * Порядок entries не задает жертву напрямую. Для NFU важны значения f:
     * минимальная frequency будет выбрана при следующем вытеснении.
     */
    printf("%-18s | ", operation);
    for (size_t i = 0; i < nfu_size(cache); ++i) {
        printf("[p%d:%d f=%zu] ",
               entries[i].page.index,
               entries[i].page.data.number,
               entries[i].frequency);
    }
    printf("\n");
}

static void print_clock_visual(const ClockSweepCache *cache, const char *operation) {
    const ClockSweepFrame *frames = clocksweep_frames(cache);

    /*
     * Для Clock Sweep показываем все frames, включая пустые. Это нужно, чтобы
     * видеть позицию hand и reference_bit каждой занятой страницы.
     */
    printf("%-18s | ", operation);
    for (size_t i = 0; i < clocksweep_capacity(cache); ++i) {
        const char *hand_marker = i == clocksweep_hand(cache) ? "H" : " ";

        if (frames[i].occupied) {
            printf("%s[p%d:%d r=%d] ",
                   hand_marker,
                   frames[i].page.index,
                   frames[i].page.data.number,
                   frames[i].reference_bit);
        } else {
            printf("%s[empty] ", hand_marker);
        }
    }
    printf("\n");
}

static void print_rr_visual(const RoundRobinCache *cache, const char *operation) {
    const RRPage *pages = rr_pages(cache);

    /*
     * Round Robin хранит только плотную часть массива [0, size). Маркер H
     * показывает позицию следующего вытеснения.
     */
    printf("%-18s | ", operation);
    for (size_t i = 0; i < rr_size(cache); ++i) {
        const char *hand_marker = i == rr_hand_position(cache) ? "H" : " ";
        printf("%s[p%d:%d] ", hand_marker, pages[i].index, pages[i].data.number);
    }
    printf("\n");
}

static void visualize_lru(void) {
    print_rule("LRU: exact recency order");

    Memory_Unit *cache = lru_create(3);
    if (cache == NULL) {
        puts("failed to create LRU cache");
        return;
    }

    Page one = make_lru_page(1, 10);
    Page two = make_lru_page(2, 20);
    Page three = make_lru_page(3, 30);
    Page four = make_lru_page(4, 40);

    /*
     * LRU всегда знает точный порядок свежести. Любой get/put существующей
     * страницы переносит ее в MRU-голову; новая страница вытесняет LRU-хвост.
     */
    (void)lru_put(cache, &one);
    print_lru_visual(cache, "put page 1");

    (void)lru_put(cache, &two);
    print_lru_visual(cache, "put page 2");

    (void)lru_put(cache, &three);
    print_lru_visual(cache, "put page 3");

    (void)lru_get(cache, 1, NULL);
    print_lru_visual(cache, "get page 1");

    (void)lru_put(cache, &four);
    print_lru_visual(cache, "put page 4");

    lru_destroy(cache);
}

static void visualize_nfu(void) {
    print_rule("NFU: frequency counters");

    NFUCache *cache = nfu_create(3);
    if (cache == NULL) {
        puts("failed to create NFU cache");
        return;
    }

    NFUPage one = make_nfu_page(1, 10);
    NFUPage two = make_nfu_page(2, 20);
    NFUPage three = make_nfu_page(3, 30);
    NFUPage four = make_nfu_page(4, 40);

    /*
     * NFU не хранит порядок свежести. Он считает обращения и вытесняет страницу
     * с минимальной frequency. При равенстве в этой реализации побеждает
     * самый старый frame.
     */
    (void)nfu_put(cache, &one);
    print_nfu_visual(cache, "put page 1");

    (void)nfu_put(cache, &two);
    print_nfu_visual(cache, "put page 2");

    (void)nfu_put(cache, &three);
    print_nfu_visual(cache, "put page 3");

    (void)nfu_get(cache, 1, NULL);
    print_nfu_visual(cache, "get page 1");

    (void)nfu_get(cache, 1, NULL);
    print_nfu_visual(cache, "get page 1");

    (void)nfu_get(cache, 2, NULL);
    print_nfu_visual(cache, "get page 2");

    (void)nfu_put(cache, &four);
    print_nfu_visual(cache, "put page 4");

    nfu_destroy(cache);
}

static void visualize_clocksweep(void) {
    print_rule("Clock Sweep: second chance bits");

    ClockSweepCache *cache = clocksweep_create(3);
    if (cache == NULL) {
        puts("failed to create Clock Sweep cache");
        return;
    }

    ClockSweepPage one = make_clock_page(1, 10);
    ClockSweepPage two = make_clock_page(2, 20);
    ClockSweepPage three = make_clock_page(3, 30);
    ClockSweepPage four = make_clock_page(4, 40);
    ClockSweepPage five = make_clock_page(5, 50);

    /*
     * r=1 означает "страница недавно использовалась". При вставке page 4 все
     * заполненные frames сначала получают второй шанс и сбрасывают r в 0, затем
     * clock hand вытесняет первый frame с r=0.
     */
    (void)clocksweep_put(cache, &one);
    print_clock_visual(cache, "put page 1");

    (void)clocksweep_put(cache, &two);
    print_clock_visual(cache, "put page 2");

    (void)clocksweep_put(cache, &three);
    print_clock_visual(cache, "put page 3");

    (void)clocksweep_put(cache, &four);
    print_clock_visual(cache, "put page 4");

    /*
     * Page 2 получает второй шанс через get. Следующая вставка сбросит ее r,
     * пройдет дальше и вытеснит page 3, потому что у page 3 r уже равен 0.
     */
    (void)clocksweep_get(cache, 2, NULL);
    print_clock_visual(cache, "get page 2");

    (void)clocksweep_put(cache, &five);
    print_clock_visual(cache, "put page 5");

    clocksweep_destroy(cache);
}

static void visualize_round_robin(void) {
    print_rule("Round Robin: fixed replacement pointer");

    RoundRobinCache *cache = rr_create(3);
    if (cache == NULL) {
        puts("failed to create Round Robin cache");
        return;
    }

    RRPage one = make_rr_page(1, 10);
    RRPage two = make_rr_page(2, 20);
    RRPage three = make_rr_page(3, 30);
    RRPage four = make_rr_page(4, 40);
    RRPage five = make_rr_page(5, 50);

    /*
     * Round Robin не измеряет свежесть и частоту. Новая страница вытесняет
     * позицию hand, затем hand переходит к следующей позиции массива.
     */
    (void)rr_put(cache, &one);
    print_rr_visual(cache, "put page 1");

    (void)rr_put(cache, &two);
    print_rr_visual(cache, "put page 2");

    (void)rr_put(cache, &three);
    print_rr_visual(cache, "put page 3");

    /*
     * get не влияет на hand: page 1 все равно будет вытеснена первой, потому
     * что hand стоит на позиции 0.
     */
    (void)rr_get(cache, 1, NULL);
    print_rr_visual(cache, "get page 1");

    (void)rr_put(cache, &four);
    print_rr_visual(cache, "put page 4");

    (void)rr_put(cache, &five);
    print_rr_visual(cache, "put page 5");

    rr_destroy(cache);
}

int main(void) {
    /*
     * Каждый сценарий создает собственный cache, поэтому демонстрации
     * независимы и не переносят состояние между алгоритмами.
     */
    visualize_lru();
    visualize_nfu();
    visualize_clocksweep();
    visualize_round_robin();
    return 0;
}
