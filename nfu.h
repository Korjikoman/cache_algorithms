#ifndef CACHE_ALGORITHMS_NFU_H
#define CACHE_ALGORITHMS_NFU_H

#include <stddef.h>
#include <stdint.h>
#include "helpers/hash_table/hash_table.h"

/*
 * NFU (Not Frequently Used) cache для страниц с целочисленным индексом.
 *
 * Идея алгоритма: у каждой страницы есть счетчик обращений. При добавлении,
 * обновлении и успешном чтении счетчик увеличивается. Когда cache заполнен,
 * вытесняется страница с наименьшим счетчиком.
 *
 * Классический NFU не задает единое правило для равных счетчиков. Здесь для
 * предсказуемости используется tie-breaker "самая старая страница": если
 * несколько страниц имеют одинаковый минимальный счетчик, вытесняется та, что
 * была добавлена раньше остальных. Это удобно для тестов и отладки.
 */

/*
 * Коды возврата публичных операций.
 *
 * NFU_FALSE/NFU_TRUE используются для get/contains/remove/frequency.
 * NFU_UPDATED/NFU_INSERTED/NFU_EVICTED описывают результат nfu_put().
 * NFU_ERROR означает некорректные аргументы или ошибку внутреннего индекса.
 */
#define NFU_FALSE 0
#define NFU_TRUE 1
#define NFU_UPDATED 2
#define NFU_INSERTED 3
#define NFU_EVICTED 4
#define NFU_ERROR -1

typedef struct NFUData {
    /* Учебная полезная нагрузка. Алгоритм использует NFUPage.index. */
    int number;
} NFUData;

typedef struct NFUPage {
    NFUData data; /* Полезная нагрузка страницы. */
    int index;    /* Уникальный ключ страницы внутри NFU cache. */
} NFUPage;

typedef struct NFUEntry {
    NFUPage page;      /* Сама страница, сохраненная в cache. */
    size_t frequency;  /* Сколько раз страница была использована. */
    uint64_t age;      /* Порядковый номер вставки для tie-breaker. */
} NFUEntry;

typedef struct NFUCache {
    NFUEntry *entries; /* Заполненная часть массива находится в диапазоне [0, size). */
    size_t capacity;   /* Максимальное количество страниц. */
    size_t size;       /* Текущее количество страниц. */
    uint64_t next_age; /* Монотонный счетчик вставок новых страниц. */

    HashTable * page_index; /* index -> NFUEntry* */
} NFUCache;

/*
 * Создает cache на capacity страниц.
 * capacity == 0 считается ошибкой, потому что вытеснять и хранить нечего.
 */
NFUCache *nfu_create(size_t capacity);

/*
 * Освобождает массив entries, hash table и сам объект.
 * NULL допустим и игнорируется.
 */
void nfu_destroy(NFUCache *cache);

/*
 * Основная операция добавления/обновления страницы.
 * Возвращает:
 *   NFU_INSERTED - новая страница добавлена без вытеснения;
 *   NFU_UPDATED  - страница уже была в cache, данные обновлены, счетчик вырос;
 *   NFU_EVICTED  - cache был полон, вытеснена наименее часто используемая;
 *   NFU_ERROR    - некорректные аргументы.
 */
int nfu_put(NFUCache *cache, const NFUPage *page);

/*
 * Возвращает cache при успешной операции
 * и NULL при ошибке аргументов.
 */
NFUCache *nfu_insert(NFUCache *cache, const NFUPage *page);

/*
 * Успешный get считается обращением к странице, поэтому он увеличивает
 * frequency найденной записи.
 */
int nfu_get(NFUCache *cache, int index, NFUPage *out_page);

/* Проверка наличия не считается использованием и не меняет счетчик frequency. */
int nfu_contains(const NFUCache *cache, int index);

/*
 * Удаляет страницу из плотного массива entries.
 *
 * Для сохранения O(1) последняя запись массива может быть перенесена на место
 * удаленной. После такого переноса hash table обязательно получает новый
 * указатель на переехавшую запись.
 */
int nfu_remove(NFUCache *cache, int index);

/*
 * Очищает cache без уничтожения объекта.
 * capacity сохраняется, size и next_age сбрасываются в 0.
 */
void nfu_clear(NFUCache *cache);

/* Текущее количество страниц. Для NULL возвращает 0. */
size_t nfu_size(const NFUCache *cache);

/* Максимальное количество страниц. Для NULL возвращает 0. */
size_t nfu_capacity(const NFUCache *cache);

/*
 * Возвращает внутренний массив entries.
 * Валидна только заполненная часть [0, nfu_size(cache)).
 */
const NFUEntry *nfu_entries(const NFUCache *cache);

/*
 * Возвращает NFU_TRUE и записывает счетчик в out_frequency, если страница есть.
 * Возвращает NFU_FALSE, если страницы нет. Сам вызов счетчик не увеличивает.
 */
int nfu_frequency(const NFUCache *cache, int index, size_t *out_frequency);

/* Печатает страницы вместе с frequency и age. */
void nfu_print_cache(const NFUCache *cache);

#endif /* CACHE_ALGORITHMS_NFU_H */
