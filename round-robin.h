#ifndef CACHE_ALGORITHMS_ROUND_ROBIN_H
#define CACHE_ALGORITHMS_ROUND_ROBIN_H

#include <stddef.h>

/*
 * Round Robin cache для страниц с целочисленным индексом.
 *
 * Алгоритм не пытается оценивать свежесть или частоту обращений. Cache хранит
 * страницы в плотном массиве, а поле hand указывает позицию, которая будет
 * вытеснена следующей при переполнении.
 *
 * Для быстрого поиска используется hash table index -> RRPage*. Указатели
 * ведут на элементы внутреннего массива pages, поэтому при перестановках
 * страниц реализация обязана обновлять hash table.
 */

/*
 * Коды возврата публичных операций.
 *
 * RR_FALSE/RR_TRUE используются в get/contains/remove.
 * RR_UPDATED/RR_INSERTED/RR_EVICTED описывают исход rr_put().
 * RR_ERROR означает некорректные аргументы или ошибку внутренней структуры.
 */
#define RR_FALSE 0
#define RR_TRUE 1
#define RR_UPDATED 2
#define RR_INSERTED 3
#define RR_EVICTED 4
#define RR_ERROR -1

typedef struct RRData {
    /* Учебная полезная нагрузка. Алгоритм вытеснения использует RRPage.index. */
    int number;
} RRData;

typedef struct RRPage {
    RRData data; /* Данные страницы. */
    int index;   /* Уникальный ключ страницы внутри cache. */
} RRPage;

/*
 * Непрозрачная структура cache.
 * Поля определены в round-robin.c, чтобы внешний код не менял hand и массив
 * страниц напрямую.
 */
typedef struct RoundRobinCache RoundRobinCache;

/*
 * Создает cache на capacity страниц.
 * capacity == 0 некорректна: указателю hand некуда ссылаться.
 */
RoundRobinCache *rr_create(size_t capacity);

/*
 * Освобождает массив страниц, hash table и сам объект cache.
 * NULL допустим и игнорируется.
 */
void rr_destroy(RoundRobinCache *cache);

/*
 * Если страница уже есть — обновляет данные.
 * Если cache не заполнен — добавляет страницу.
 * Если cache заполнен — вытесняет страницу на позиции hand.
 *
 * В отличие от LRU/NFU, обновление существующей страницы не двигает hand:
 * Round Robin не дает преимуществ часто или недавно использованным страницам.
 */
int rr_put(RoundRobinCache *cache, const RRPage *page);

/*
 * Совместимая обертка над rr_put().
 * Возвращает cache при успешном put и NULL при RR_ERROR.
 */
RoundRobinCache *rr_insert(RoundRobinCache *cache, const RRPage *page);

/*
 * Ищет страницу по index и при успехе копирует ее в out_page.
 * get не меняет hand и не переставляет страницы.
 */
int rr_get(const RoundRobinCache *cache, int index, RRPage *out_page);

/* Проверяет наличие страницы через hash table без изменения состояния cache. */
int rr_contains(const RoundRobinCache *cache, int index);

/*
 * Удаляет страницу и сохраняет плотность массива [0, size).
 *
 * Если удаляется не последний элемент, последняя страница переносится на
 * освободившуюся позицию, а hash table обновляет указатель на нее.
 */
int rr_remove(RoundRobinCache *cache, int index);

/*
 * Очищает cache без освобождения самого объекта.
 * После вызова size=0, hand=0, capacity остается прежней.
 */
void rr_clear(RoundRobinCache *cache);

/* Текущее количество страниц. Для NULL возвращает 0. */
size_t rr_size(const RoundRobinCache *cache);

/* Максимальное количество страниц. Для NULL возвращает 0. */
size_t rr_capacity(const RoundRobinCache *cache);

/* Позиция следующего вытеснения. Для NULL возвращает 0. */
size_t rr_hand_position(const RoundRobinCache *cache);

/*
 * Возвращает внутренний массив страниц.
 * Валидны только элементы [0, rr_size(cache)).
 * Указатель принадлежит cache и становится недействительным после destroy().
 */
const RRPage *rr_pages(const RoundRobinCache *cache);

/* Печатает массив страниц и отмечает позицию hand. */
void rr_print_cache(const RoundRobinCache *cache);

#endif /* CACHE_ALGORITHMS_ROUND_ROBIN_H */
