#include "round-robin.h"

#include <stdint.h>

#include "helpers/hash_table/hash_table.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Round Robin cache использует самый простой порядок вытеснения:
 * есть массив страниц и указатель hand. Когда cache заполнен, новая страница
 * заменяет элемент pages[hand], после чего hand сдвигается на следующую
 * позицию по кругу.
 *
 * В отличие от LRU и NFU, успешные get/update не влияют на будущую жертву.
 */
struct RoundRobinCache {
    RRPage *pages;  /* Плотный массив: валидны элементы [0, size). */
    size_t capacity; /* Максимальное число страниц. */
    size_t size;     /* Количество занятых элементов в pages. */
    size_t hand;     /* Позиция, которая будет вытеснена следующей. */

    /*
     * key   = RRPage.index
     * value = RRPage* внутри массива cache->pages
     *
     * HashTable НЕ владеет value, она только хранит указатель.
     */
    HashTable *page_index;
};

static RRPage *rr_find_page(const RoundRobinCache *cache, int index);
static size_t rr_page_position(const RoundRobinCache *cache, const RRPage *page_ptr);
static size_t rr_next_hand(const RoundRobinCache *cache);

/*
 * Быстрый поиск страницы по index.
 * Hash table возвращает указатель прямо на элемент массива cache->pages.
 */
static RRPage *rr_find_page(const RoundRobinCache *cache, int index) {
    void *value = NULL;

    if (cache == NULL || cache->page_index == NULL) {
        return NULL;
    }

    if (hash_table_get(cache->page_index, index, &value) != HASH_TABLE_TRUE) {
        return NULL;
    }

    return (RRPage *)value;
}

/*
 * Переводит указатель на элемент pages обратно в индекс массива.
 * Вызывается только для указателей, полученных из rr_find_page().
 */
static size_t rr_page_position(const RoundRobinCache *cache, const RRPage *page_ptr) {
    return (size_t)(page_ptr - cache->pages);
}

/* Следующая позиция hand с учетом кольцевого массива. */
static size_t rr_next_hand(const RoundRobinCache *cache) {
    return (cache->hand + 1U) % cache->capacity;
}

RoundRobinCache *rr_create(size_t capacity) {
    if (capacity == 0) {
        return NULL;
    }

    /*
     * Hash table создается размером capacity * 2 + 1, поэтому заранее
     * проверяем, что вычисление не переполнит size_t.
     */
    if (capacity > (SIZE_MAX - 1U) / 2U) {
        return NULL;
    }

    RoundRobinCache *cache = (RoundRobinCache *)malloc(sizeof(*cache));
    if (cache == NULL) {
        return NULL;
    }

    cache->pages = (RRPage *)calloc(capacity, sizeof(*cache->pages));
    if (cache->pages == NULL) {
        free(cache);
        return NULL;
    }

    /*
     * Берём hash table с запасом.
     * Даже если cache заполнен, таблица будет иметь низкую load factor.
     */
    cache->page_index = hash_table_create(capacity * 2U + 1U);
    if (cache->page_index == NULL) {
        free(cache->pages);
        free(cache);
        return NULL;
    }

    cache->capacity = capacity;
    cache->size = 0;
    cache->hand = 0;

    return cache;
}

void rr_destroy(RoundRobinCache *cache) {
    if (cache == NULL) {
        return;
    }

    hash_table_destroy(cache->page_index);
    free(cache->pages);
    free(cache);
}

int rr_put(RoundRobinCache *cache, const RRPage *page) {
    if (cache == NULL || page == NULL ||
        cache->pages == NULL || cache->page_index == NULL ||
        cache->capacity == 0) {
        return RR_ERROR;
    }

    /*
     * Сценарий 1: страница уже есть в cache.
     *
     * Просто обновляем данные на месте. Указатель в hash table остается
     * корректным, потому что адрес элемента массива не меняется.
     * Round Robin не меняет hand при обновлении.
     */
    RRPage *existing_page = rr_find_page(cache, page->index);
    if (existing_page != NULL) {
        *existing_page = *page;
        return RR_UPDATED;
    }

    /*
     * Сценарий 2: в cache еще есть свободное место.
     *
     * Кладем страницу в конец заполненной части массива. Пока size < capacity,
     * hand не двигается: вытеснений еще не было, и первая жертва останется
     * на позиции 0.
     */
    if (cache->size < cache->capacity) {
        size_t position = cache->size;

        cache->pages[position] = *page;

        int put_result = hash_table_put(cache->page_index,
                                        page->index,
                                        &cache->pages[position]);

        if (put_result != HASH_TABLE_INSERTED) {
            /*
             * Страница уже записана в массив, но логически еще не добавлена:
             * size не увеличен. Поэтому достаточно очистить эту ячейку.
             */
            memset(&cache->pages[position], 0, sizeof(*cache->pages));
            return RR_ERROR;
        }

        cache->size++;
        return RR_INSERTED;
    }

    /*
     * Сценарий 3: cache заполнен.
     *
     * Вытесняем страницу на позиции hand. Адрес этой ячейки не меняется, поэтому
     * новый ключ можно привязать к тому же &cache->pages[position].
     */
    size_t position = cache->hand;
    int victim_index = cache->pages[position].index;

    /*
     * Сначала добавляем новый index в hash table.
     * Состояние массива еще не меняем.
     *
     * Если вставка не удалась, cache остается прежним: старый victim_index все
     * еще указывает на старую страницу в массиве.
     */
    int put_result = hash_table_put(cache->page_index,
                                    page->index,
                                    &cache->pages[position]);

    if (put_result != HASH_TABLE_INSERTED) {
        return RR_ERROR;
    }

    /*
     * Теперь убираем старый index. Успешное удаление возвращает
     * HASH_TABLE_REMOVED, потому что это отдельный результат операции remove.
     */
    int remove_result = hash_table_remove(cache->page_index, victim_index);
    if (remove_result != HASH_TABLE_REMOVED) {
        /*
         * Не удалось удалить старый ключ. Убираем новый ключ, чтобы таблица
         * снова соответствовала массиву до изменения pages[position].
         */
        (void)hash_table_remove(cache->page_index, page->index);
        return RR_ERROR;
    }

    cache->pages[position] = *page;
    cache->hand = rr_next_hand(cache);

    return RR_EVICTED;
}

RoundRobinCache *rr_insert(RoundRobinCache *cache, const RRPage *page) {
    int result = rr_put(cache, page);
    return result == RR_ERROR ? NULL : cache;
}

int rr_get(const RoundRobinCache *cache, int index, RRPage *out_page) {
    if (cache == NULL || cache->pages == NULL || cache->page_index == NULL) {
        return RR_FALSE;
    }

    RRPage *page = rr_find_page(cache, index);
    if (page == NULL) {
        return RR_FALSE;
    }

    if (out_page != NULL) {
        *out_page = *page;
    }

    /*
     * В Round Robin get не меняет порядок и не двигает hand.
     * Это намеренно: алгоритм вытесняет по кругу, не по статистике обращений.
     */
    return RR_TRUE;
}

int rr_contains(const RoundRobinCache *cache, int index) {
    if (cache == NULL || cache->page_index == NULL) {
        return RR_FALSE;
    }

    return hash_table_contains(cache->page_index, index);
}

int rr_remove(RoundRobinCache *cache, int index) {
    if (cache == NULL || cache->pages == NULL || cache->page_index == NULL) {
        return RR_FALSE;
    }

    RRPage *page_ptr = rr_find_page(cache, index);
    if (page_ptr == NULL) {
        return RR_FALSE;
    }

    size_t position = rr_page_position(cache, page_ptr);
    size_t last = cache->size - 1U;
    size_t old_hand = cache->hand;

    /*
     * Чтобы удаление было O(1), не делаем memmove.
     * Если удаляем не последний элемент, переносим последний элемент
     * на место удаляемого. Порядок массива для Round Robin не является
     * историей обращений, поэтому такая перестановка допустима.
     */
    if (position != last) {
        RRPage moved_page = cache->pages[last];

        /*
         * Последняя страница переедет на position.
         * Значит, в hash table нужно обновить её указатель.
         */
        int update_result = hash_table_put(cache->page_index,
                                           moved_page.index,
                                           &cache->pages[position]);

        if (update_result != HASH_TABLE_UPDATED) {
            return RR_ERROR;
        }

        /*
         * После успешного обновления moved_page в таблице удаляем ключ
         * удаляемой страницы. Если remove сломался, возвращаем указатель
         * moved_page на старое место, чтобы не ухудшать согласованность.
         */
        int remove_result = hash_table_remove(cache->page_index, index);
        if (remove_result != HASH_TABLE_REMOVED) {
            (void)hash_table_put(cache->page_index,
                                 moved_page.index,
                                 &cache->pages[last]);
            return RR_ERROR;
        }

        cache->pages[position] = moved_page;

        /*
         * Если hand указывал на последний элемент, а этот элемент переехал,
         * нужно перенести hand на новую позицию этого элемента.
         *
         * Если hand указывал на удаляемую position, он остается на position:
         * следующей жертвой станет страница, которая туда переехала.
         */
        if (old_hand == last) {
            cache->hand = position;
        }
    } else {
        int remove_result = hash_table_remove(cache->page_index, index);
        if (remove_result != HASH_TABLE_REMOVED) {
            return RR_ERROR;
        }
    }

    cache->size--;
    /*
     * Последняя ячейка больше не входит в диапазон [0, size), но очищаем ее,
     * чтобы печать и отладчик не показывали устаревшие данные.
     */
    memset(&cache->pages[cache->size], 0, sizeof(*cache->pages));

    /*
     * После удаления hand всегда должен ссылаться либо на валидный элемент
     * плотной части массива, либо на 0 при пустом cache.
     */
    if (cache->size == 0) {
        cache->hand = 0;
    } else if (cache->hand >= cache->size) {
        cache->hand = 0;
    }

    return RR_TRUE;
}

void rr_clear(RoundRobinCache *cache) {
    if (cache == NULL || cache->pages == NULL || cache->page_index == NULL) {
        return;
    }

    /*
     * Массив страниц принадлежит cache, поэтому clear просто зануляет
     * существующее хранилище и очищает внешний индекс.
     */
    memset(cache->pages, 0, cache->capacity * sizeof(*cache->pages));
    cache->size = 0;
    cache->hand = 0;

    hash_table_clear(cache->page_index);
}

size_t rr_size(const RoundRobinCache *cache) {
    return cache == NULL ? 0 : cache->size;
}

size_t rr_capacity(const RoundRobinCache *cache) {
    return cache == NULL ? 0 : cache->capacity;
}

size_t rr_hand_position(const RoundRobinCache *cache) {
    return cache == NULL ? 0 : cache->hand;
}

const RRPage *rr_pages(const RoundRobinCache *cache) {
    return cache == NULL ? NULL : cache->pages;
}

void rr_print_cache(const RoundRobinCache *cache) {
    if (cache == NULL) {
        printf("Round Robin cache: <null>\n");
        return;
    }

    printf("Round Robin cache: size=%zu capacity=%zu hand=%zu [",
           cache->size,
           cache->capacity,
           cache->hand);

    for (size_t i = 0; i < cache->size; ++i) {
        printf("%s%s{pos=%zu, index=%d, number=%d}",
               i == 0 ? "" : ", ",
               i == cache->hand ? "HAND->" : "",
               i,
               cache->pages[i].index,
               cache->pages[i].data.number);
    }

    printf("]\n");
}
