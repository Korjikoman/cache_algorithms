#ifndef CACHE_ALGORITHMS_ROUND_ROBIN_H
#define CACHE_ALGORITHMS_ROUND_ROBIN_H

#include <stddef.h>

#define RR_FALSE 0
#define RR_TRUE 1
#define RR_UPDATED 2
#define RR_INSERTED 3
#define RR_EVICTED 4
#define RR_ERROR -1

typedef struct RRData {
    int number;
} RRData;

typedef struct RRPage {
    RRData data;
    int index;
} RRPage;

typedef struct RoundRobinCache RoundRobinCache;

RoundRobinCache *rr_create(size_t capacity);
void rr_destroy(RoundRobinCache *cache);

/*
 * Если страница уже есть — обновляет данные.
 * Если cache не заполнен — добавляет страницу.
 * Если cache заполнен — вытесняет страницу на позиции hand.
 */
int rr_put(RoundRobinCache *cache, const RRPage *page);

RoundRobinCache *rr_insert(RoundRobinCache *cache, const RRPage *page);

int rr_get(const RoundRobinCache *cache, int index, RRPage *out_page);
int rr_contains(const RoundRobinCache *cache, int index);

int rr_remove(RoundRobinCache *cache, int index);
void rr_clear(RoundRobinCache *cache);

size_t rr_size(const RoundRobinCache *cache);
size_t rr_capacity(const RoundRobinCache *cache);
size_t rr_hand_position(const RoundRobinCache *cache);

/*
 * Возвращает внутренний массив страниц.
 * Валидны только элементы [0, rr_size(cache)).
 */
const RRPage *rr_pages(const RoundRobinCache *cache);

void rr_print_cache(const RoundRobinCache *cache);

#endif /* CACHE_ALGORITHMS_ROUND_ROBIN_H */