#include "lru.h"

#include "helpers/hash_table/hash_table.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Внутреннее устройство LRU:
 *   - hash table дает O(1) средний поиск Page.index -> LRUNode*;
 *   - двусвязный список хранит точный порядок использования.
 *
 * Важно поддерживать обе структуры синхронно. Если узел есть в списке, его
 * index должен быть в page_index. Если ключа нет в page_index, соответствующий
 * узел не должен оставаться достижимым из списка.
 */
typedef struct HashTable HashTable;
typedef struct LRUNode LRUNode;

struct LRUNode {
    Page page;     /* Страница, хранящаяся в cache. */
    LRUNode *prev; /* Более свежий сосед в списке. */
    LRUNode *next; /* Более старый сосед в списке. */
};


typedef struct Memory_Unit {
    size_t capacity;       /* Максимальное количество страниц. */
    size_t size;           /* Текущее количество страниц. */
    HashTable *page_index; /* Быстрый поиск узла списка по Page.index. */
    LRUNode *head;         /* Самая недавно использованная страница. */
    LRUNode *tail;         /* Самая давно использованная страница. */
    Page *snapshot;        /* Снимок порядка MRU -> LRU для печати и тестов. */
} Memory_Unit;


static LRUNode *lru_node_create(const Page *page);
static void lru_attach_front(Memory_Unit *mem, LRUNode *node);
static void lru_detach(Memory_Unit *mem, LRUNode *node);
static void lru_move_node_to_front(Memory_Unit *mem, LRUNode *node);
static LRUNode *lru_find_node(const Memory_Unit *mem, int index);

Memory_Unit *lru_create(size_t capacity) {
    if (capacity == 0) {
        return NULL;
    }
    /*
     * Ниже создается hash table размера capacity * 2 + 1.
     * Проверка защищает вычисление от переполнения size_t.
     */
    if (capacity > (SIZE_MAX - 1U) / 2U) {
        return NULL;
    }

    Memory_Unit *mem = (Memory_Unit *)malloc(sizeof(*mem));
    if (mem == NULL) {
        return NULL;
    }


    /*
     * Таблица хранит index -> LRUNode*. Емкость берем с запасом, чтобы при
     * полной LRU cache вставка нового ключа перед вытеснением старого редко
     * требовала расширения таблицы.
     */
    mem->page_index = hash_table_create(capacity * 2U + 1U);
    if (mem->page_index == NULL) {
        free(mem);
        return NULL;
    }

    /*
     * snapshot не участвует в алгоритме вытеснения. Он нужен для функций
     * lru_pages()/тестов, где удобнее читать порядок страниц как массив.
     */
    mem->snapshot = (Page *)calloc(capacity, sizeof(*mem->snapshot));
    if (mem->snapshot == NULL) {
        hash_table_destroy(mem->page_index);
        free(mem);
        return NULL;
    }

    mem->capacity = capacity;
    mem->size = 0;
    mem->head = NULL;
    mem->tail = NULL;
    return mem;
}

void lru_destroy(Memory_Unit *mem) {
    if (mem == NULL) {
        return;
    }

    lru_clear(mem);
    hash_table_destroy(mem->page_index);
    free(mem->snapshot);
    free(mem);
}

static LRUNode *lru_node_create(const Page *page) {
    LRUNode *node = (LRUNode *)malloc(sizeof(*node));
    if (node == NULL) {
        return NULL;
    }

    node->page = *page;
    node->prev = NULL;
    node->next = NULL;
    return node;
}

/*
 * Ставит node в голову списка: node становится MRU-страницей.
 *
 * Функция предполагает, что node уже не находится в списке. Если список был
 * пуст, этот же узел становится и head, и tail.
 */
static void lru_attach_front(Memory_Unit *mem, LRUNode *node) {
    node->prev = NULL;
    node->next = mem->head;

    if (mem->head != NULL) {
        mem->head->prev = node;
    } else {
        mem->tail = node;
    }

    mem->head = node;
}

/*
 * Убирает node из списка, не освобождая память под сам узел.
 *
 * Это позволяет использовать одну и ту же функцию для перемещения узла в MRU
 * и для окончательного удаления/вытеснения.
 */
static void lru_detach(Memory_Unit *mem, LRUNode *node) {
    if (node->prev != NULL) {
        node->prev->next = node->next;
    } else {
        mem->head = node->next;
    }

    if (node->next != NULL) {
        node->next->prev = node->prev;
    } else {
        mem->tail = node->prev;
    }

    node->prev = NULL;
    node->next = NULL;
}

static void lru_move_node_to_front(Memory_Unit *mem, LRUNode *node) {
    /*
     * Если узел уже MRU, порядок не меняется. Это частый путь для повторных
     * get/put самой свежей страницы.
     */
    if (node == mem->head) {
        return;
    }

    lru_detach(mem, node);
    lru_attach_front(mem, node);
}


static LRUNode *lru_find_node(const Memory_Unit *mem, int index) {
    void *value = NULL;

    if (mem == NULL || mem->page_index == NULL) {
        return NULL;
    }

    /*
     * Hash table возвращает void*, потому что она generic.
     * В LRU все значения являются LRUNode*.
     */
    if (hash_table_get(mem->page_index, index, &value) != HASH_TABLE_TRUE) {
        return NULL;
    }

    return (LRUNode *)value;
}

int lru_put(Memory_Unit *mem, const Page *page) {
    if (mem == NULL || page == NULL || mem->page_index == NULL || mem->capacity == 0) {
        return LRU_ERROR;
    }

    /*
     * Сначала обрабатываем hit. В этом случае размер cache не меняется,
     * вытеснение не требуется, а обновленная страница становится MRU.
     */
    LRUNode *node = lru_find_node(mem, page->index);
    if (node != NULL) {
        /*
         * Повторная вставка той же страницы обновляет данные и считается
         * использованием страницы, поэтому узел переносится в голову списка.
         */
        node->page = *page;
        lru_move_node_to_front(mem, node);
        return LRU_UPDATED;
    }

    /*
     * Miss: создаем новый узел отдельно от структур cache. До успешной записи
     * в hash table состояние cache остается прежним.
     */
    node = lru_node_create(page);
    if (node == NULL) {
        return LRU_ERROR;
    }

    /*
     * Сначала добавляем новый узел в hash table. Если таблица не сможет
     * расшириться, состояние LRU cache не изменится.
     */
    int table_result = hash_table_put(mem->page_index, page->index, node);
    if (table_result != HASH_TABLE_INSERTED && table_result != HASH_TABLE_UPDATED) {
        free(node);
        return LRU_ERROR;
    }

    if (mem->size == mem->capacity) {
        LRUNode *victim = mem->tail;
        if (victim == NULL) {
            /*
             * size == capacity при пустом списке означает поврежденное
             * внутреннее состояние. Откатываем уже добавленный ключ.
             */
            hash_table_remove(mem->page_index, page->index);
            free(node);
            return LRU_ERROR;
        }
        /*
         * Хвост списка - самая давно использованная страница. После успешной
         * вставки нового ключа в таблицу можно безопасно убрать victim.
         */
        lru_detach(mem, victim);
        int remove_result = hash_table_remove(mem->page_index, victim->page.index);
        if (remove_result != HASH_TABLE_REMOVED) {
            /*
             * Если старый ключ не удалось удалить, новый ключ тоже убирается
             * из таблицы, чтобы не оставить page_index указывающим на node,
             * которого нет в списке.
             */
            hash_table_remove(mem->page_index, page->index);
            free(node);
            return LRU_ERROR;
        }
        free(victim);

        lru_attach_front(mem, node);
        return LRU_EVICTED;
    }

    lru_attach_front(mem, node);
    mem->size++;
    return LRU_INSERTED;
}

Memory_Unit *lru_insert(Memory_Unit *mem, const Page *page) {
    int result = lru_put(mem, page);
    return result == LRU_ERROR ? NULL : mem;
}

int lru_get(Memory_Unit *mem, int index, Page *out_page) {
    if (mem == NULL || mem->page_index == NULL) {
        return LRU_FALSE;
    }

    LRUNode *node = lru_find_node(mem, index);
    if (node == NULL) {
        return LRU_FALSE;
    }

    if (out_page != NULL) {
        *out_page = node->page;
    }
    /*
     * Для LRU успешное чтение является использованием страницы, поэтому
     * найденный узел становится MRU.
     */
    lru_move_node_to_front(mem, node);
    return LRU_TRUE;
}

int lru_contains(const Memory_Unit *mem, int index) {
    return lru_find_node(mem, index) == NULL ? LRU_FALSE : LRU_TRUE;
}

int lru_remove(Memory_Unit *mem, int index) {
    if (mem == NULL || mem->page_index == NULL) {
        return LRU_FALSE;
    }

    LRUNode *node = lru_find_node(mem, index);
    if (node == NULL) {
        return LRU_FALSE;
    }

    /*
     * Сначала удаляем ключ из hash table. Если это не удалось, список лучше
     * не трогать: иначе в таблице останется указатель на освобожденный узел.
     */
    int remove_result = hash_table_remove(mem->page_index, index);
    if (remove_result != HASH_TABLE_REMOVED) {
        return LRU_ERROR;
    }
    lru_detach(mem, node);
    free(node);
    mem->size--;
    return LRU_TRUE;
}

void lru_clear(Memory_Unit *mem) {
    if (mem == NULL) {
        return;
    }

    /*
     * Узлы выделялись по одному через malloc, поэтому очищаем список линейным
     * проходом от head к tail.
     */
    LRUNode *node = mem->head;
    while (node != NULL) {
        LRUNode *next = node->next;
        free(node);
        node = next;
    }

    mem->head = NULL;
    mem->tail = NULL;
    mem->size = 0;

    if (mem->page_index != NULL) {
        hash_table_clear(mem->page_index);
    }

}

size_t lru_size(const Memory_Unit *mem) {
    return mem == NULL ? 0 : mem->size;
}

size_t lru_capacity(const Memory_Unit *mem) {
    return mem == NULL ? 0 : mem->capacity;
}

const Page *lru_pages(const Memory_Unit *mem) {
    if (mem == NULL || mem->snapshot == NULL) {
        return NULL;
    }

    /*
     * Основное хранилище LRU - список, а не массив. Для удобного вывода
     * собираем актуальный порядок страниц в заранее выделенный snapshot.
     *
     * Функция логически const, но snapshot хранится внутри Memory_Unit и
     * обновляется при каждом вызове. Поэтому нужен локальный cast.
     */
    Memory_Unit *mutable_mem = (Memory_Unit *)mem;
    (void)lru_copy_pages(mem, mutable_mem->snapshot, mem->capacity);
    return mutable_mem->snapshot;
}

void lru_print_memory(const Memory_Unit *mem) {
    if (mem == NULL) {
        printf("LRU memory: <null>\n");
        return;
    }

    printf("LRU memory: size=%zu capacity=%zu [MRU", mem->size, mem->capacity);
    for (LRUNode *node = mem->head; node != NULL; node = node->next) {
        printf(" -> {index=%d, number=%d}", node->page.index, node->page.data.number);
    }
    printf(" -> LRU]\n");
}

int lru_replace_pages(Page *p1, Page *p2) {
    if (p1 == NULL || p2 == NULL) {
        return LRU_ERROR;
    }

    Page tmp = *p1;
    *p1 = *p2;
    *p2 = tmp;
    return LRU_TRUE;
}
size_t lru_copy_pages(const Memory_Unit *mem, Page *out_pages, size_t max_count) {
    if (mem == NULL || out_pages == NULL || max_count ==0 ) {
        return 0;
    }
    size_t copied = 0;

    /*
     * Копирование идет в том же порядке, в котором работает алгоритм:
     * сначала MRU, затем все более старые страницы до LRU.
     */
    for (LRUNode * node = mem->head; node != NULL && copied < max_count ;node = node->next) {
        out_pages[copied] = node->page;
        copied++;
    }
    return copied;
}
