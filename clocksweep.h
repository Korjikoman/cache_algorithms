#ifndef CACHE_ALGORITHMS_CLOCKSWEEP_H
#define CACHE_ALGORITHMS_CLOCKSWEEP_H

#include <stddef.h>
#include "helpers/hash_table/hash_table.h"

/*
 * Clock Sweep cache, он же "second chance" replacement algorithm.
 *
 * Алгоритм хранит страницы в фиксированном массиве frames. У каждого frame есть
 * reference_bit:
 *   1 - страница недавно использовалась и получает "второй шанс";
 *   0 - страницу можно вытеснить, если clock hand дошла до нее.
 *
 * При переполнении clock hand идет по кругу:
 *   - если reference_bit == 1, бит сбрасывается в 0, hand идет дальше;
 *   - если reference_bit == 0, frame вытесняется и туда ставится новая страница.
 *
 * Hash table хранит index -> ClockSweepFrame*. Frames не перемещаются в памяти,
 * поэтому эти указатели остаются стабильными до destroy() или clear().
 */

/*
 * Коды возврата публичных операций.
 *
 * CLOCK_SWEEP_FALSE/CLOCK_SWEEP_TRUE используются в get/contains/remove.
 * CLOCK_SWEEP_UPDATED/CLOCK_SWEEP_INSERTED/CLOCK_SWEEP_EVICTED описывают
 * результат clocksweep_put().
 * CLOCK_SWEEP_ERROR означает некорректные аргументы или внутреннюю ошибку.
 */
#define CLOCK_SWEEP_FALSE 0
#define CLOCK_SWEEP_TRUE 1
#define CLOCK_SWEEP_UPDATED 2
#define CLOCK_SWEEP_INSERTED 3
#define CLOCK_SWEEP_EVICTED 4
#define CLOCK_SWEEP_ERROR -1

typedef struct ClockSweepData {
    int number;
} ClockSweepData;

typedef struct ClockSweepPage {
    ClockSweepData data; /* Полезная нагрузка страницы. */
    int index;           /* Уникальный ключ страницы внутри cache. */
} ClockSweepPage;

typedef struct ClockSweepFrame {
    ClockSweepPage page;  /* Страница frame. Значима только при occupied == 1. */
    int reference_bit;    /* Second-chance бит: 1 после вставки/get/update. */
    int occupied;         /* 1 - frame занят, 0 - frame свободен. */
} ClockSweepFrame;

typedef struct ClockSweepCache {
    ClockSweepFrame *frames; /* Фиксированный массив frames длиной capacity. */
    size_t capacity;         /* Максимальное количество страниц. */
    size_t size;             /* Количество занятых frames. */
    size_t hand;             /* Позиция clock hand: следующий кандидат на обход. */
    HashTable *page_index;   /* Быстрый поиск frame по ClockSweepPage.index. */
} ClockSweepCache;

/*
 * Создает cache на capacity frames.
 * capacity == 0 некорректна: clock hand не сможет ходить по кругу.
 */
ClockSweepCache *clocksweep_create(size_t capacity);

/*
 * Освобождает массив frames, hash table и сам объект.
 * NULL допустим и игнорируется.
 */
void clocksweep_destroy(ClockSweepCache *cache);

/*
 * Добавляет или обновляет страницу.
 * Возвращает:
 *   CLOCK_SWEEP_INSERTED - новая страница заняла свободный frame;
 *   CLOCK_SWEEP_UPDATED  - страница уже была в cache, данные обновлены;
 *   CLOCK_SWEEP_EVICTED  - cache был полон, одна страница вытеснена;
 *   CLOCK_SWEEP_ERROR    - некорректные аргументы.
 */
int clocksweep_put(ClockSweepCache *cache, const ClockSweepPage *page);

/* Возвращает cache при успехе и NULL при ошибке. */
ClockSweepCache *clocksweep_insert(ClockSweepCache *cache, const ClockSweepPage *page);

/* Успешное чтение выставляет reference_bit найденной страницы в 1. */
int clocksweep_get(ClockSweepCache *cache, int index, ClockSweepPage *out_page);

/* contains только проверяет наличие и не меняет reference_bit. */
int clocksweep_contains(const ClockSweepCache *cache, int index);

/*
 * Удаляет страницу и освобождает соответствующий frame.
 * После удаления hand ставится на освободившуюся позицию, чтобы следующая
 * вставка без вытеснения переиспользовала этот frame.
 */
int clocksweep_remove(ClockSweepCache *cache, int index);

/*
 * Очищает cache без уничтожения объекта.
 * Все frames становятся свободными, size=0, hand=0.
 */
void clocksweep_clear(ClockSweepCache *cache);

/* Количество занятых frames. Для NULL возвращает 0. */
size_t clocksweep_size(const ClockSweepCache *cache);

/* Общее количество frames. Для NULL возвращает 0. */
size_t clocksweep_capacity(const ClockSweepCache *cache);

/* Текущая позиция clock hand. Для NULL возвращает 0. */
size_t clocksweep_hand(const ClockSweepCache *cache);

/*
 * Возвращает внутренний массив frames длиной clocksweep_capacity(cache).
 * Каждый frame нужно проверять через occupied.
 */
const ClockSweepFrame *clocksweep_frames(const ClockSweepCache *cache);

/*
 * Возвращает reference_bit страницы без изменения состояния cache.
 * Полезно для тестов и терминальной визуализации алгоритма.
 */
int clocksweep_reference_bit(const ClockSweepCache *cache, int index, int *out_reference_bit);

/* Печатает frames, reference_bit и позицию hand. */
void clocksweep_print_cache(const ClockSweepCache *cache);

#endif /* CACHE_ALGORITHMS_CLOCKSWEEP_H */
