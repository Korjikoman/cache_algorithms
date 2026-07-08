#ifndef CACHE_ALGORITHMS_LRU_H
#define CACHE_ALGORITHMS_LRU_H

#include <stddef.h>

/*
 * LRU (Least Recently Used) cache для страниц с целочисленным индексом.
 *
 * Реализация использует:
 *   1. hash table index -> LRUNode для быстрого поиска страницы;
 *   2. двусвязный список для порядка использования.
 *
 * Голова списка - самая недавно использованная страница (MRU), хвост списка -
 * самая давно использованная страница (LRU) и кандидат на вытеснение.
 *
 * Все публичные операции принимают указатель на Memory_Unit. Структура скрыта
 * от вызывающего кода, чтобы снаружи нельзя было нарушить синхронизацию между
 * двусвязным списком, hash table и снимком snapshot.
 */

/*
 * Единый набор кодов возврата для операций LRU.
 *
 * LRU_FALSE/LRU_TRUE используются для булевых проверок и операций remove/get.
 * LRU_UPDATED/LRU_INSERTED/LRU_EVICTED подробно описывают результат lru_put().
 * LRU_ERROR означает некорректные аргументы или внутреннюю ошибку выделения
 * памяти/индекса.
 */
#define LRU_FALSE 0
#define LRU_TRUE 1
#define LRU_UPDATED 2
#define LRU_INSERTED 3
#define LRU_EVICTED 4
#define LRU_ERROR -1

typedef struct Data {
    /* Учебная полезная нагрузка. Алгоритму важен только Page.index. */
    int number;
} Data;

typedef struct Page {
    Data data; /* Полезная нагрузка страницы. */
    int index; /* Уникальный ключ страницы внутри LRU cache. */
} Page;


/*
 * Непрозрачная структура cache.
 *
 * Пользователь получает только указатель и работает с cache через функции ниже.
 * Реальное определение находится в lru.c.
 */
typedef struct Memory_Unit Memory_Unit;

/*
 * Создает LRU cache на capacity страниц.
 *
 * capacity == 0 считается ошибкой: cache без места не может выполнить ни одну
 * вставку. При ошибке выделения памяти возвращается NULL.
 */
Memory_Unit *lru_create(size_t capacity);

/*
 * Освобождает все узлы списка, hash table, snapshot и сам Memory_Unit.
 * NULL допустим и просто игнорируется.
 */
void lru_destroy(Memory_Unit *mem);

/*
 * Основная операция добавления/обновления страницы.
 * Возвращает:
 *   LRU_INSERTED - новая страница добавлена без вытеснения;
 *   LRU_UPDATED  - страница уже была в cache, данные обновлены, страница стала MRU;
 *   LRU_EVICTED  - cache был полон, LRU-страница вытеснена;
 *   LRU_ERROR    - некорректные аргументы.
 */
int lru_put(Memory_Unit *mem, const Page *page);

/*
 * Функция возвращает memory unit при
 * успешной вставке/обновлении и NULL при ошибке аргументов.
 */
Memory_Unit *lru_insert(Memory_Unit *mem, const Page *page);

/*
 * Поиск страницы по индексу. Успешный get считается использованием страницы,
 * поэтому найденный узел перемещается в голову списка.
 */
int lru_get(Memory_Unit *mem, int index, Page *out_page);

/* Проверка наличия идет через hash table и не меняет LRU-порядок. */
int lru_contains(const Memory_Unit *mem, int index);

/*
 * Удаляет страницу из cache независимо от ее позиции в LRU-списке.
 *
 * Возвращает LRU_TRUE при успешном удалении, LRU_FALSE если страницы нет,
 * LRU_ERROR если нарушилась внутренняя синхронизация с hash table.
 */
int lru_remove(Memory_Unit *mem, int index);

/*
 * Очищает cache, но не уничтожает сам объект.
 * После вызова capacity сохраняется, size становится 0.
 */
void lru_clear(Memory_Unit *mem);

/* Текущее количество страниц. Для NULL возвращает 0. */
size_t lru_size(const Memory_Unit *mem);

/* Максимальное количество страниц. Для NULL возвращает 0. */
size_t lru_capacity(const Memory_Unit *mem);

/*
 * Возвращает снимок страниц в порядке MRU -> LRU.
 *
 * Указатель принадлежит Memory_Unit и остается валидным до следующего вызова
 * lru_pages(), lru_clear(), lru_destroy() или операции, меняющей cache.
 */
const Page *lru_pages(const Memory_Unit *mem);

/* Печатает текущее состояние cache в человекочитаемом виде. */
void lru_print_memory(const Memory_Unit *mem);

/* Меняет местами две Page. Оставлено как маленькая учебная helper-функция. */
int lru_replace_pages(Page *p1, Page *p2);

/*
 * Копирует до max_count страниц в out_pages в порядке MRU -> LRU.
 * Возвращает фактическое количество скопированных элементов.
 */
size_t lru_copy_pages(const Memory_Unit *mem, Page *out_pages, size_t max_count);
#endif /* CACHE_ALGORITHMS_LRU_H */
