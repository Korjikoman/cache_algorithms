#include "nfu.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * NFU хранит страницы в плотном массиве entries.
 *
 * Быстрый путь get/update идет через hash table index -> NFUEntry*. Вытеснение
 * требует линейного прохода по массиву, потому что нужно найти минимальный
 * frequency и, при равенстве, минимальный age.
 */
static void nfu_bump_frequency(NFUEntry *entry);
static size_t nfu_find_victim_position(const NFUCache *cache);

NFUCache *nfu_create(size_t capacity) {
    if (capacity == 0) {
        return NULL;
    }

    NFUCache *cache = (NFUCache *)malloc(sizeof(*cache));
    if (cache == NULL) {
        return NULL;
    }

    /*
     * Неиспользуемая часть массива получает нули.
     * Логически валидными остаются только первые cache->size записей.
     */
    cache->entries = (NFUEntry *)calloc(capacity, sizeof(*cache->entries));
    if (cache->entries == NULL) {
        free(cache);
        return NULL;
    }

    /*
     * Таблица хранит указатели на элементы entries. При переносе entry внутри
     * массива эти указатели обязательно обновляются.
     */
    cache->page_index = hash_table_create(capacity * 2U +1U);
    if (cache->page_index == NULL) {
        free(cache->entries);
        free(cache);
        return NULL;
    }

    cache->capacity = capacity;
    cache->size = 0;
    cache->next_age = 0;
    return cache;
}

void nfu_destroy(NFUCache *cache) {
    if (cache == NULL) {
        return;
    }
    if (cache->page_index != NULL) {
        hash_table_destroy(cache->page_index);
    }

    free(cache->entries);
    free(cache);
}


static NFUEntry * nfu_find_entry(const NFUCache * cache, int index) {
    void * value = NULL;
    if (cache == NULL || cache->page_index == NULL) {
        return NULL;
    }

    /*
     * Hash table generic и возвращает void*. В NFU все значения являются
     * указателями на элементы массива cache->entries.
     */
    if (hash_table_get(cache->page_index, index, &value) != HASH_TABLE_TRUE) {
        return NULL;
    }
    return (NFUEntry * )value;
}

/* Защищаем счетчик от переполнения: после SIZE_MAX он остается насыщенным. */
static void nfu_bump_frequency(NFUEntry *entry) {
    if (entry->frequency < SIZE_MAX) {
        entry->frequency++;
    }
}

/*
 * Ищет жертву для вытеснения:
 *   1. минимальный frequency;
 *   2. при равном frequency минимальный age, то есть самая старая вставка.
 */
static size_t nfu_find_victim_position(const NFUCache *cache) {
    size_t victim = 0;

    for (size_t i = 1; i < cache->size; ++i) {
        const NFUEntry *current = &cache->entries[i];
        const NFUEntry *best = &cache->entries[victim];

        if (current->frequency < best->frequency ||
            (current->frequency == best->frequency && current->age < best->age)) {
            victim = i;
        }
    }

    return victim;
}

int nfu_put(NFUCache *cache, const NFUPage *page) {
    if (cache == NULL || page == NULL ||
        cache->entries == NULL || cache->page_index == NULL ||
        cache->capacity == 0) {
        return NFU_ERROR;
        }

    /*
     * Hit: страница уже находится в cache.
     * Обновление данных считается использованием, поэтому frequency растет.
     */
    NFUEntry *entry = nfu_find_entry(cache, page->index);

    if (entry != NULL) {
        entry->page = *page;
        nfu_bump_frequency(entry);
        return NFU_UPDATED;
    }

    /*
     * Miss: новая страница стартует с frequency=1.
     * age фиксирует порядок вставки и больше не меняется, даже если frequency
     * позже увеличится через get/update.
     */
    NFUEntry new_entry;
    new_entry.page = *page;
    new_entry.frequency = 1;
    new_entry.age = cache->next_age++;

    if (cache->size < cache->capacity) {
        size_t position = cache->size;

        cache->entries[position] = new_entry;

        if (hash_table_put(cache->page_index,
                           page->index,
                           &cache->entries[position]) != HASH_TABLE_INSERTED) {
            /*
             * size еще не увеличен, поэтому запись логически не стала частью
             * cache. Очищаем ячейку и возвращаем ошибку.
             */
            memset(&cache->entries[position], 0, sizeof(*cache->entries));
            return NFU_ERROR;
                           }

        cache->size++;
        return NFU_INSERTED;
    }

    /*
     * Cache заполнен: выбираем жертву по правилу NFU.
     * После удаления старого ключа позиция массива переиспользуется под новую
     * страницу, поэтому size не меняется.
     */
    size_t victim_position = nfu_find_victim_position(cache);
    int victim_index = cache->entries[victim_position].page.index;

    if (hash_table_remove(cache->page_index, victim_index) != HASH_TABLE_REMOVED) {
        return NFU_ERROR;
    }

    cache->entries[victim_position] = new_entry;

    if (hash_table_put(cache->page_index,
                       page->index,
                       &cache->entries[victim_position]) != HASH_TABLE_INSERTED) {
        /*
         * На этом пути старая запись уже вытеснена из hash table.
         * Обнуляем frame-позицию, чтобы не оставлять страницу, которую нельзя
         * найти по индексу. Функция сообщает об ошибке вызывающему коду.
         */
        memset(&cache->entries[victim_position], 0, sizeof(*cache->entries));
        return NFU_ERROR;
                       }

    return NFU_EVICTED;
}

NFUCache *nfu_insert(NFUCache *cache, const NFUPage *page) {
    int result = nfu_put(cache, page);
    return result == NFU_ERROR ? NULL : cache;
}

int nfu_get(NFUCache *cache, int index, NFUPage *out_page) {
    if (cache == NULL || cache->entries == NULL) {
        return NFU_FALSE;
    }

    NFUEntry * entry = nfu_find_entry(cache, index);
    if (entry == NULL) {
        return NFU_FALSE;
    }

    if (out_page != NULL) {
        *out_page =  entry->page;
    }
    /*
     * Успешное чтение является обращением к странице, поэтому NFU увеличивает
     * frequency. contains/frequency такого эффекта не имеют.
     */
    nfu_bump_frequency(entry);
    return NFU_TRUE;
}

int nfu_contains(const NFUCache *cache, int index) {
    return nfu_find_entry(cache, index) == NULL ? NFU_FALSE : NFU_TRUE;
}
int nfu_remove(NFUCache *cache, int index) {
    if (cache == NULL || cache->entries == NULL || cache->page_index == NULL) {
        return NFU_FALSE;
    }

    NFUEntry *entry = nfu_find_entry(cache, index);
    if (entry == NULL) {
        return NFU_FALSE;
    }

    /*
     * entry указывает внутрь массива entries. Разность указателей дает позицию
     * удаляемого элемента в плотной части [0, size).
     */
    size_t position = (size_t)(entry - cache->entries);
    size_t last = cache->size - 1;

    /*
     * Сначала удаляем ключ удаляемой страницы. Если это не удалось, массив
     * остается нетронутым и указатели в hash table не становятся висячими.
     */
    if (hash_table_remove(cache->page_index, index) != HASH_TABLE_REMOVED) {
        return NFU_ERROR;
    }

    if (position != last) {
        /*
         * Для O(1) удаления переносим последнюю запись на освободившуюся
         * позицию. Порядок entries не используется алгоритмом, поэтому такая
         * перестановка не меняет NFU-семантику.
         */
        cache->entries[position] = cache->entries[last];

        /*
         * Последняя запись переехала на место удаленной.
         * Поэтому нужно обновить указатель в hash table.
         */
        int moved_index = cache->entries[position].page.index;

        if (hash_table_put(cache->page_index, moved_index, &cache->entries[position]) != HASH_TABLE_UPDATED) {
            return NFU_ERROR;
        }
    }

    cache->size--;
    /* Очищаем ячейку за пределами [0, size), чтобы отладочный вывод был чистым. */
    memset(&cache->entries[cache->size], 0, sizeof(*cache->entries));

    return NFU_TRUE;
}
void nfu_clear(NFUCache *cache) {
    if (cache == NULL || cache->entries == NULL) {
        return;
    }

    /*
     * clear не освобождает массив entries. Он только сбрасывает содержимое,
     * счетчик вставок и внешний индекс.
     */
    memset(cache->entries, 0, cache->capacity * sizeof(*cache->entries));
    cache->size = 0;
    cache->next_age = 0;
    if (cache->page_index != NULL) {
        hash_table_clear(cache->page_index);
    }
}

size_t nfu_size(const NFUCache *cache) {
    return cache == NULL ? 0 : cache->size;
}

size_t nfu_capacity(const NFUCache *cache) {
    return cache == NULL ? 0 : cache->capacity;
}

const NFUEntry *nfu_entries(const NFUCache *cache) {
    return cache == NULL ? NULL : cache->entries;
}

int nfu_frequency(const NFUCache *cache, int index, size_t *out_frequency) {
    if (cache == NULL || out_frequency == NULL) {
        return NFU_FALSE;
    }

    NFUEntry*  entry = nfu_find_entry(cache, index);
    if (entry == NULL) {
        return NFU_FALSE;
    }

    /*
     * Чтение frequency нужно для тестов и диагностики. Оно не считается
     * обращением к странице и не вызывает nfu_bump_frequency().
     */
    *out_frequency = entry->frequency;
    return NFU_TRUE;
}

void nfu_print_cache(const NFUCache *cache) {
    if (cache == NULL) {
        printf("NFU cache: <null>\n");
        return;
    }

    printf("NFU cache: size=%zu capacity=%zu [", cache->size, cache->capacity);
    for (size_t i = 0; i < cache->size; ++i) {
        printf("%s{index=%d, number=%d, frequency=%zu, age=%llu}",
               i == 0 ? "" : ", ",
               cache->entries[i].page.index,
               cache->entries[i].page.data.number,
               cache->entries[i].frequency,
               (unsigned long long)cache->entries[i].age);
    }
    printf("]\n");
}
