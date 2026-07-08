#include "clocksweep.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Clock Sweep хранит страницы в массиве фиксированных frames.
 *
 * hand движется по массиву по кругу. При вытеснении frame с reference_bit=1
 * получает второй шанс: бит сбрасывается, а hand идет дальше. Frame с
 * reference_bit=0 становится жертвой.
 */
static ClockSweepFrame *clocksweep_find_frame(const ClockSweepCache *cache, int index);
static size_t clocksweep_find_free_frame(const ClockSweepCache *cache);
static size_t clocksweep_find_victim_frame(ClockSweepCache *cache);
static void clocksweep_store_page(ClockSweepCache *cache, size_t position, const ClockSweepPage *page);

ClockSweepCache *clocksweep_create(size_t capacity) {
    if (capacity == 0) {
        return NULL;
    }
    /*
     * Hash table создается размером capacity * 2 + 1.
     * Проверка предотвращает переполнение size_t при вычислении размера.
     */
    if (capacity > (SIZE_MAX - 1U) / 2U) {
        return NULL;
    }

    ClockSweepCache *cache = (ClockSweepCache *)malloc(sizeof(*cache));
    if (cache == NULL) {
        return NULL;
    }
    
    /*
     * calloc зануляет occupied/reference_bit. Значит все frames сразу считаются
     * свободными и не требуют отдельной инициализации.
     */
    cache->frames = (ClockSweepFrame *)calloc(capacity, sizeof(*cache->frames));
    if (cache->frames == NULL) {
        free(cache);
        return NULL;
    }

    /*
     * Индекс хранит page.index -> ClockSweepFrame*. Сами frames не
     * перемещаются, поэтому указатели остаются валидными до destroy().
     */
    cache->page_index = hash_table_create(capacity * 2U + 1U);
    if (cache->page_index == NULL) {
        free(cache->frames);
        free(cache);
        return NULL;
    }

    cache->capacity = capacity;
    cache->size = 0;
    cache->hand = 0;
    return cache;
}

void clocksweep_destroy(ClockSweepCache *cache) {
    if (cache == NULL) {
        return;
    }

    hash_table_destroy(cache->page_index);
    free(cache->frames);
    free(cache);
}

/*
 * Берет frame из hash table, поэтому обычный поиск страницы не обходит массив.
 * Все значения в page_index являются ClockSweepFrame*.
 */
static ClockSweepFrame *clocksweep_find_frame(const ClockSweepCache *cache, int index) {
    void *value = NULL;

    if (cache == NULL || cache->page_index == NULL) {
        return NULL;
    }

    if (hash_table_get(cache->page_index, index, &value) != HASH_TABLE_TRUE) {
        return NULL;
    }

    return (ClockSweepFrame *)value;
}

/*
 * Ищет свободный frame, начиная с текущей позиции hand. Такой порядок делает
 * поведение после remove() понятным: новая страница попадет в ближайшую
 * свободную ячейку, которую увидит clock hand.
 */
static size_t clocksweep_find_free_frame(const ClockSweepCache *cache) {
    for (size_t step = 0; step < cache->capacity; ++step) {
        size_t position = (cache->hand + step) % cache->capacity;
        if (!cache->frames[position].occupied) {
            return position;
        }
    }

    /*
     * Функция вызывается только когда size < capacity, поэтому сюда корректный
     * код не должен попадать. Возвращаем capacity как явный sentinel.
     */
    return cache->capacity;
}

/*
 * Находит frame для вытеснения в заполненном cache.
 * Проход гарантированно завершится: если все reference_bit равны 1, первый
 * круг сбросит их в 0, а второй круг выберет первый же frame.
 */
static size_t clocksweep_find_victim_frame(ClockSweepCache *cache) {
    while (1) {
        ClockSweepFrame *frame = &cache->frames[cache->hand];

        if (frame->reference_bit == 0) {
            size_t victim = cache->hand;
            /*
             * После выбора жертвы hand переходит на следующий frame круга.
             * Новая страница будет записана в victim, но следующий поиск
             * начнется уже после него.
             */
            cache->hand = (cache->hand + 1) % cache->capacity;
            return victim;
        }

        /* Страница получила второй шанс: бит сбрасывается, обход идет дальше. */
        frame->reference_bit = 0;
        cache->hand = (cache->hand + 1) % cache->capacity;
    }
}

/*
 * Общая запись страницы в frame.
 * Новая/обновленная страница всегда получает reference_bit=1, потому что сама
 * запись считается обращением к странице.
 */
static void clocksweep_store_page(ClockSweepCache *cache, size_t position, const ClockSweepPage *page) {
    cache->frames[position].page = *page;
    cache->frames[position].reference_bit = 1;
    cache->frames[position].occupied = 1;
}

int clocksweep_put(ClockSweepCache *cache, const ClockSweepPage *page) {
    if (cache == NULL || page == NULL ||
        cache->frames == NULL || cache->page_index == NULL ||
        cache->capacity == 0) {
        return CLOCK_SWEEP_ERROR;
    }

    /*
     * Hit: страница уже есть в cache.
     * Обновление данных считается обращением, поэтому reference_bit поднимается.
     */
    ClockSweepFrame *existing_frame = clocksweep_find_frame(cache, page->index);
    if (existing_frame != NULL) {
        /*
         * Обновление считается обращением к странице: данные заменяются,
         * reference_bit снова становится 1.
         */
        existing_frame->page = *page;
        existing_frame->reference_bit = 1;
        existing_frame->occupied = 1;
        return CLOCK_SWEEP_UPDATED;
    }

    if (cache->size < cache->capacity) {
        /*
         * Есть свободные frames, значит вытеснение не нужно. Ищем свободную
         * позицию от текущего hand, чтобы переиспользовать holes после remove().
         */
        size_t free_frame = clocksweep_find_free_frame(cache);
        if (free_frame == cache->capacity) {
            return CLOCK_SWEEP_ERROR;
        }

        clocksweep_store_page(cache, free_frame, page);
        if (hash_table_put(cache->page_index, page->index, &cache->frames[free_frame]) != HASH_TABLE_INSERTED) {
            /*
             * Страница была записана во frame, но не попала в индекс. Откат
             * освобождает frame, чтобы cache оставался согласованным.
             */
            memset(&cache->frames[free_frame], 0, sizeof(cache->frames[free_frame]));
            return CLOCK_SWEEP_ERROR;
        }

        cache->size++;
        /*
         * После обычной вставки hand идет за вставленный frame. При следующем
         * поиске свободного места или жертвы обход продолжится по кругу.
         */
        cache->hand = (free_frame + 1) % cache->capacity;
        return CLOCK_SWEEP_INSERTED;
    }

    /*
     * Cache заполнен: clock hand выбирает frame. Сначала привязываем новый
     * index к этому frame, затем удаляем старый index и записываем страницу.
     */
    size_t position = clocksweep_find_victim_frame(cache);
    int victim_index = cache->frames[position].page.index;
    /*
     * Сначала добавляем новый ключ к выбранному frame. До записи страницы
     * address frame уже правильный, но данные еще старые. Если put не удался,
     * состояние cache не изменилось.
     */
    if (hash_table_put(cache->page_index, page->index, &cache->frames[position]) != HASH_TABLE_INSERTED) {
        return CLOCK_SWEEP_ERROR;
    }
    if (hash_table_remove(cache->page_index, victim_index) != HASH_TABLE_REMOVED) {
        /*
         * Старый ключ не удалился, значит новый ключ нужно убрать из таблицы
         * до перезаписи frame.
         */
        (void)hash_table_remove(cache->page_index, page->index);
        return CLOCK_SWEEP_ERROR;
    }

    clocksweep_store_page(cache, position, page);
    return CLOCK_SWEEP_EVICTED;
}

ClockSweepCache *clocksweep_insert(ClockSweepCache *cache, const ClockSweepPage *page) {
    int result = clocksweep_put(cache, page);
    return result == CLOCK_SWEEP_ERROR ? NULL : cache;
}

int clocksweep_get(ClockSweepCache *cache, int index, ClockSweepPage *out_page) {
    if (cache == NULL || cache->frames == NULL || cache->page_index == NULL) {
        return CLOCK_SWEEP_FALSE;
    }

    ClockSweepFrame *frame = clocksweep_find_frame(cache, index);
    if (frame == NULL) {
        return CLOCK_SWEEP_FALSE;
    }

    if (out_page != NULL) {
        *out_page = frame->page;
    }
    /*
     * Успешное чтение дает странице второй шанс на будущем sweep.
     * contains и reference_bit intentionally не меняют этот бит.
     */
    frame->reference_bit = 1;
    return CLOCK_SWEEP_TRUE;
}

int clocksweep_contains(const ClockSweepCache *cache, int index) {
    return clocksweep_find_frame(cache, index) == NULL ? CLOCK_SWEEP_FALSE : CLOCK_SWEEP_TRUE;
}

int clocksweep_remove(ClockSweepCache *cache, int index) {
    if (cache == NULL || cache->frames == NULL || cache->page_index == NULL) {
        return CLOCK_SWEEP_FALSE;
    }

    ClockSweepFrame *frame = clocksweep_find_frame(cache, index);
    if (frame == NULL) {
        return CLOCK_SWEEP_FALSE;
    }

    /*
     * frame получен из hash table и указывает внутрь массива frames.
     * Разность указателей дает индекс освобождаемого frame.
     */
    size_t position = (size_t)(frame - cache->frames);
    if (hash_table_remove(cache->page_index, index) != HASH_TABLE_REMOVED) {
        return CLOCK_SWEEP_ERROR;
    }

    /*
     * После удаления frame становится полностью свободным: occupied=0,
     * reference_bit=0, данные страницы очищены.
     */
    memset(&cache->frames[position], 0, sizeof(cache->frames[position]));
    cache->size--;

    /*
     * После удаления удобно вернуть hand на освободившийся frame: следующая
     * вставка без вытеснения займет именно эту ячейку.
     */
    cache->hand = position;
    return CLOCK_SWEEP_TRUE;
}

void clocksweep_clear(ClockSweepCache *cache) {
    if (cache == NULL || cache->frames == NULL) {
        return;
    }

    /*
     * Все frames становятся свободными. Hash table очищается отдельно, потому
     * что она хранит внешний индекс page.index -> frame.
     */
    memset(cache->frames, 0, cache->capacity * sizeof(*cache->frames));
    cache->size = 0;
    cache->hand = 0;
    if (cache->page_index != NULL) {
        hash_table_clear(cache->page_index);
    }
}

size_t clocksweep_size(const ClockSweepCache *cache) {
    return cache == NULL ? 0 : cache->size;
}

size_t clocksweep_capacity(const ClockSweepCache *cache) {
    return cache == NULL ? 0 : cache->capacity;
}

size_t clocksweep_hand(const ClockSweepCache *cache) {
    return cache == NULL ? 0 : cache->hand;
}

const ClockSweepFrame *clocksweep_frames(const ClockSweepCache *cache) {
    return cache == NULL ? NULL : cache->frames;
}

int clocksweep_reference_bit(const ClockSweepCache *cache, int index, int *out_reference_bit) {
    if (cache == NULL || out_reference_bit == NULL) {
        return CLOCK_SWEEP_FALSE;
    }

    ClockSweepFrame *frame = clocksweep_find_frame(cache, index);
    if (frame == NULL) {
        return CLOCK_SWEEP_FALSE;
    }

    /*
     * Диагностический accessor: читает бит без эффекта "обращения".
     */
    *out_reference_bit = frame->reference_bit;
    return CLOCK_SWEEP_TRUE;
}

void clocksweep_print_cache(const ClockSweepCache *cache) {
    if (cache == NULL) {
        printf("Clock Sweep cache: <null>\n");
        return;
    }

    printf("Clock Sweep cache: size=%zu capacity=%zu hand=%zu [",
           cache->size,
           cache->capacity,
           cache->hand);

    for (size_t i = 0; i < cache->capacity; ++i) {
        const ClockSweepFrame *frame = &cache->frames[i];
        printf("%s%s", i == 0 ? "" : ", ", i == cache->hand ? "H->" : "");

        if (frame->occupied) {
            printf("{index=%d, number=%d, ref=%d}",
                   frame->page.index,
                   frame->page.data.number,
                   frame->reference_bit);
        } else {
            printf("{empty}");
        }
    }

    printf("]\n");
}
