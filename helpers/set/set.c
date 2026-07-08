#include "set.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * Set реализован отдельной таблицей для строк.
 *
 * В отличие от helpers/hash_table, здесь каждый бакет хранит указатель на
 * SetEntry, а Set владеет копией строки. Удаление не использует tombstone:
 * после освобождения бакета кластер пробирования перестраивается вручную.
 */
#define SET_MIN_CAPACITY 8

static size_t normalize_capacity(size_t capacity);
static int set_find_slot(const Set *set, const void *value, size_t len, uint64_t hash, size_t *index);
static int set_place_existing(Set *set, SetEntry *entry);
static int set_rehash(Set *set, size_t new_capacity);
static int set_ensure_capacity_for_insert(Set *set);
static int set_assign_node(Set *set, const void *value, size_t len, uint64_t hash, size_t index);
static int set_add_raw(Set *set, const void *value, size_t len, uint64_t hash);
static int set_contains_raw(const Set *set, const void *value, size_t len, uint64_t hash);
static void set_free_index(Set *set, size_t index);
static void set_repair_cluster_after_remove(Set *set, size_t empty_index);
static int set_add_entry_copy(Set *res, const SetEntry *entry);
static uint64_t default_hash(const char *key, size_t len);

/* Таблица должна иметь хотя бы несколько бакетов, иначе первое же добавление
 * упрется в деление по модулю нуля или в немедленное расширение. */
static size_t normalize_capacity(size_t capacity) {
    return capacity < SET_MIN_CAPACITY ? SET_MIN_CAPACITY : capacity;
}

Set *set_create(size_t capacity) {
    Set *new_set = (Set *)malloc(sizeof(*new_set));
    if (new_set == NULL) {
        return NULL;
    }

    /*
     * Нормализованная capacity гарантирует, что хеширование по модулю
     * capacity всегда корректно и есть место для первых вставок.
     */
    new_set->capacity = normalize_capacity(capacity);
    new_set->size = 0;


    new_set->members = (SetEntry **)calloc(new_set->capacity, sizeof(*new_set->members));
    if (new_set->members == NULL) {
        free(new_set);
        return NULL;
    }

    return new_set;
}

int set_add(Set *set, const void *value) {
    return set_add_str(set, (const char *)value);
}

int set_add_str(Set *set, const char *value) {
    if (set == NULL || value == NULL) {
        return SET_FALSE;
    }

    /*
     * Внутренние функции работают с парой pointer+len. Это позволяет
     * set_remove() принимать строки без обязательного завершающего '\0'.
     */
    size_t len = strlen(value);
    uint64_t hash = hashFunc(value, len);
    return set_add_raw(set, value, len, hash);
}

/*
 * Ищет либо уже существующее значение, либо первый свободный бакет для вставки.
 * Возвращаемые коды:
 *   SET_TRUE  - значение найдено, index указывает на него;
 *   SET_FALSE - значение не найдено, index указывает на свободный бакет;
 *   SET_CIRCULAR_ERROR - таблица полностью пройдена без свободного бакета.
 */
static int set_find_slot(const Set *set, const void *value, size_t len, uint64_t hash, size_t *index) {
    if (set == NULL || value == NULL || index == NULL || set->members == NULL || set->capacity == 0) {
        return SET_FALSE;
    }

    /*
     * Стартовый бакет задается хешем. При коллизии идем вперед по кругу,
     * пока не найдем такую же строку или первый свободный бакет.
     */
    size_t current = (size_t)(hash % set->capacity);

    for (size_t probes = 0; probes < set->capacity; ++probes) {
        SetEntry *entry = set->members[current];

        if (entry == NULL) {
            /*
             * NULL завершает цепочку поиска: если строка не встретилась раньше,
             * ее нет в множестве. Этот же бакет подходит для вставки.
             */
            *index = current;
            return SET_FALSE;
        }

        if (entry->hash == hash && entry->len == len && memcmp(entry->value, value, len) == 0) {
            /*
             * Сначала сравниваем hash и len как быстрый фильтр, затем байты
             * строки. Хеш-коллизии возможны, поэтому memcmp обязателен.
             */
            *index = current;
            return SET_TRUE;
        }

        current = (current + 1) % set->capacity;
    }

    return SET_CIRCULAR_ERROR;
}

int __get_index(Set *set, const void *value, size_t len, uint64_t hash, uint64_t *index) {
    size_t local_index = 0;
    int result = set_find_slot(set, value, len, hash, &local_index);

    /*
     * Обертка сохраняет старую сигнатуру с uint64_t*, но внутри set_find_slot
     * использует size_t, потому что это естественный тип индекса массива.
     */
    if (index != NULL) {
        *index = (uint64_t)local_index;
    }

    return result;
}

/* Кладет уже выделенный SetEntry в новую таблицу при рехешировании. */
static int set_place_existing(Set *set, SetEntry *entry) {
    size_t index = 0;
    int result = set_find_slot(set, entry->value, entry->len, entry->hash, &index);

    if (result != SET_FALSE) {
        return result;
    }

    set->members[index] = entry;
    set->size++;
    return SET_TRUE;
}

/* Перестраивает таблицу без копирования строк: SetEntry переезжают как есть. */
static int set_rehash(Set *set, size_t new_capacity) {
    if (set == NULL) {
        return SET_FALSE;
    }

    new_capacity = normalize_capacity(new_capacity);
    SetEntry **old_members = set->members;
    size_t old_capacity = set->capacity;
    size_t old_size = set->size;

    /*
     * Рехеширование переносит сами SetEntry*, а не копирует строки.
     * Владение строками остается у тех же entry.
     */
    SetEntry **new_members = (SetEntry **)calloc(new_capacity, sizeof(*new_members));
    if (new_members == NULL) {
        return SET_MALLOC_FAILED;
    }

    set->members = new_members;
    set->capacity = new_capacity;
    set->size = 0;

    for (size_t i = 0; i < old_capacity; ++i) {
        if (old_members[i] != NULL) {
            int placed = set_place_existing(set, old_members[i]);
            if (placed != SET_TRUE) {
                /*
                 * При ошибке возвращаем старую таблицу. Entry не освобождаем:
                 * они по-прежнему принадлежат Set и остаются в old_members.
                 */
                free(new_members);
                set->members = old_members;
                set->capacity = old_capacity;
                set->size = old_size;
                return placed;
            }
        }
    }

    free(old_members);
    return SET_TRUE;
}

static int set_ensure_capacity_for_insert(Set *set) {
    if (set == NULL) {
        return SET_FALSE;
    }

    if (set->capacity == 0) {
        return set_rehash(set, SET_MIN_CAPACITY);
    }

    /*
     * Учитываем будущую вставку. При высокой заполненности линейное
     * пробирование резко дорожает, поэтому таблица расширяется заранее.
     */
    double fullness_after_insert = (double)(set->size + 1) / (double)set->capacity;
    if (fullness_after_insert <= MAX_FULLNESS_RATIO) {
        return SET_TRUE;
    }

    if (set->capacity > (SIZE_MAX / 2)) {
        return SET_MALLOC_ERROR;
    }

    return set_rehash(set, set->capacity * 2);
}

/* Создает новый узел. Строка копируется и завершается '\0' для удобной отладки. */
static int set_assign_node(Set *set, const void *value, size_t len, uint64_t hash, size_t index) {
    SetEntry *entry = (SetEntry *)malloc(sizeof(*entry));
    if (entry == NULL) {
        return SET_MALLOC_FAILED;
    }

    entry->value = (char *)calloc(len + 1, sizeof(*entry->value));
    if (entry->value == NULL) {
        free(entry);
        return SET_MALLOC_FAILED;
    }

    if (len > 0) {
        memcpy(entry->value, value, len);
    }
    /*
     * calloc уже поставил завершающий '\0'. Это не нужно для сравнения, но
     * удобно для вывода и отладки строк как обычных C-строк.
     */
    entry->hash = hash;
    entry->len = len;

    set->members[index] = entry;
    return SET_TRUE;
}

static int set_contains_raw(const Set *set, const void *value, size_t len, uint64_t hash) {
    size_t index = 0;
    return set_find_slot(set, value, len, hash, &index);
}

static int set_add_raw(Set *set, const void *value, size_t len, uint64_t hash) {
    if (set == NULL || value == NULL) {
        return SET_FALSE;
    }

    size_t index = 0;
    int result = set_find_slot(set, value, len, hash, &index);
    if (result == SET_TRUE) {
        return SET_ALREADY_PRESENT;
    }
    if (result != SET_FALSE) {
        return result;
    }

    /*
     * Расширение может изменить capacity и стартовый бакет, поэтому индекс,
     * найденный до ensure_capacity, нельзя использовать после рехеша.
     */
    result = set_ensure_capacity_for_insert(set);
    if (result != SET_TRUE) {
        return result;
    }

    /*
     * После расширения индекс мог измениться, поэтому ищем свободный бакет
     * заново уже в актуальной таблице.
     */
    result = set_find_slot(set, value, len, hash, &index);
    if (result != SET_FALSE) {
        return result == SET_TRUE ? SET_ALREADY_PRESENT : result;
    }

    result = set_assign_node(set, value, len, hash, index);
    if (result != SET_TRUE) {
        return result;
    }

    set->size++;
    return SET_TRUE;
}

static void set_free_index(Set *set, size_t index) {
    if (set == NULL || set->members == NULL || index >= set->capacity || set->members[index] == NULL) {
        return;
    }

    /*
     * Set владеет строкой и самой SetEntry, поэтому освобождает оба объекта.
     */
    free(set->members[index]->value);
    free(set->members[index]);
    set->members[index] = NULL;
}

/*
 * При открытой адресации простое удаление элемента разрывает цепочку поиска.
 * Поэтому все элементы после удаленного бакета до первого NULL временно
 * вынимаются и вставляются заново в текущую таблицу.
 */
static void set_repair_cluster_after_remove(Set *set, size_t empty_index) {
    size_t index = (empty_index + 1) % set->capacity;

    while (set->members[index] != NULL) {
        SetEntry *entry = set->members[index];
        set->members[index] = NULL;
        set->size--;
        /*
         * Элемент временно вынимается и вставляется заново. Это может сместить
         * его ближе к идеальному бакету и восстанавливает корректный поиск для
         * всех элементов после удаленной позиции.
         */
        (void)set_place_existing(set, entry);
        index = (index + 1) % set->capacity;
    }
}

size_t __get_len(const char *value) {
    return value == NULL ? 0 : strlen(value);
}

uint64_t hashFunc(const void *value, size_t len) {
    if (value == NULL) {
        return 0;
    }

    return default_hash((const char *)value, len);
}

/* FNV-1a 64-bit: простая стабильная хеш-функция для строковых байтов. */
static uint64_t default_hash(const char *key, size_t len) {
    uint64_t hash = 14695981039346656037ULL;

    for (size_t i = 0; i < len; ++i) {
        hash ^= (unsigned char)key[i];
        hash *= 1099511628211ULL;
    }

    return hash;
}

int set_contains(Set *set, const void *value) {
    return set_contains_str(set, (const char *)value);
}

int set_contains_str(Set *set, const char *string) {
    if (set == NULL || string == NULL) {
        return SET_FALSE;
    }

    size_t len = strlen(string);
    uint64_t hash = hashFunc(string, len);
    return set_contains_raw(set, string, len, hash) == SET_TRUE ? SET_TRUE : SET_FALSE;
}

void set_destroy(Set *set) {
    if (set == NULL) {
        return;
    }

    set_clear(set);
    free(set->members);
    free(set);
}

int set_remove(Set *set, const char *value, size_t len) {
    if (set == NULL || value == NULL || set->members == NULL || set->capacity == 0) {
        return SET_FALSE;
    }

    size_t index = 0;
    uint64_t hash = hashFunc(value, len);
    int result = set_find_slot(set, value, len, hash, &index);
    if (result != SET_TRUE) {
        return SET_FALSE;
    }

    /*
     * После освобождения бакета в цепочке пробирования появляется разрыв.
     * set_repair_cluster_after_remove() закрывает его перестановкой следующих
     * элементов до первого NULL.
     */
    set_free_index(set, index);
    set->size--;
    set_repair_cluster_after_remove(set, index);
    return SET_TRUE;
}

int set_remove_str(Set *set, const char *string) {
    if (string == NULL) {
        return SET_FALSE;
    }

    return set_remove(set, string, strlen(string));
}

size_t set_size(const Set *set) {
    return set == NULL ? 0 : set->size;
}

int set_clear(Set *set) {
    if (set == NULL || set->members == NULL) {
        return SET_FALSE;
    }

    /*
     * clear проходит по всем бакетам, потому что элементы распределены по
     * таблице хешированием и не лежат компактно.
     */
    for (size_t i = 0; i < set->capacity; ++i) {
        set_free_index(set, i);
    }

    set->size = 0;
    return SET_TRUE;
}

static int set_add_entry_copy(Set *res, const SetEntry *entry) {
    /*
     * Операции union/intersection/difference создают независимое множество.
     * Поэтому строка копируется через set_add_raw(), а не переносится entry.
     */
    int result = set_add_raw(res, entry->value, entry->len, entry->hash);
    return result == SET_ALREADY_PRESENT ? SET_TRUE : result;
}

int set_union(Set *res, Set *a, Set *b) {
    if (res == NULL || a == NULL || b == NULL) {
        return SET_FALSE;
    }
    if (res->size != 0) {
        return SET_OCCUPIED_ERROR;
    }

    /*
     * Обходим физические бакеты, потому что Set не хранит отдельный компактный
     * список элементов.
     */
    for (size_t i = 0; i < a->capacity; ++i) {
        if (a->members[i] != NULL) {
            int result = set_add_entry_copy(res, a->members[i]);
            if (result != SET_TRUE) {
                return result;
            }
        }
    }

    for (size_t i = 0; i < b->capacity; ++i) {
        if (b->members[i] != NULL) {
            int result = set_add_entry_copy(res, b->members[i]);
            if (result != SET_TRUE) {
                return result;
            }
        }
    }

    return SET_TRUE;
}

bool __set_members_equals(const SetEntry *a, const SetEntry *b) {
    if (a == NULL || b == NULL) {
        return false;
    }

    /*
     * Хеш и длина ускоряют отрицательный результат, но окончательное равенство
     * подтверждается сравнением байтов.
     */
    return a->hash == b->hash && a->len == b->len && memcmp(a->value, b->value, a->len) == 0;
}

int set_intersection(Set *res, Set *a, Set *b) {
    if (res == NULL || a == NULL || b == NULL) {
        return SET_FALSE;
    }
    if (res->size != 0) {
        return SET_OCCUPIED_ERROR;
    }

    for (size_t i = 0; i < a->capacity; ++i) {
        if (a->members[i] != NULL &&
            set_contains_raw(b, a->members[i]->value, a->members[i]->len, a->members[i]->hash) == SET_TRUE) {
            int result = set_add_entry_copy(res, a->members[i]);
            if (result != SET_TRUE) {
                return result;
            }
        }
    }

    return SET_TRUE;
}

int set_difference(Set *res, Set *a, Set *b) {
    if (res == NULL || a == NULL || b == NULL) {
        return SET_FALSE;
    }
    if (res->size != 0) {
        return SET_OCCUPIED_ERROR;
    }

    for (size_t i = 0; i < a->capacity; ++i) {
        if (a->members[i] != NULL &&
            set_contains_raw(b, a->members[i]->value, a->members[i]->len, a->members[i]->hash) != SET_TRUE) {
            int result = set_add_entry_copy(res, a->members[i]);
            if (result != SET_TRUE) {
                return result;
            }
        }
    }

    return SET_TRUE;
}

int set_symmetric_difference(Set *res, Set *a, Set *b) {
    if (res == NULL || a == NULL || b == NULL) {
        return SET_FALSE;
    }
    if (res->size != 0) {
        return SET_OCCUPIED_ERROR;
    }

    for (size_t i = 0; i < a->capacity; ++i) {
        if (a->members[i] != NULL &&
            set_contains_raw(b, a->members[i]->value, a->members[i]->len, a->members[i]->hash) != SET_TRUE) {
            int result = set_add_entry_copy(res, a->members[i]);
            if (result != SET_TRUE) {
                return result;
            }
        }
    }

    for (size_t i = 0; i < b->capacity; ++i) {
        if (b->members[i] != NULL &&
            set_contains_raw(a, b->members[i]->value, b->members[i]->len, b->members[i]->hash) != SET_TRUE) {
            int result = set_add_entry_copy(res, b->members[i]);
            if (result != SET_TRUE) {
                return result;
            }
        }
    }

    return SET_TRUE;
}

int set_is_subset(const Set *a, const Set *b) {
    if (a == NULL || b == NULL) {
        return SET_FALSE;
    }

    /*
     * a является подмножеством b только если каждый элемент a найден в b.
     */
    for (size_t i = 0; i < a->capacity; ++i) {
        if (a->members[i] != NULL &&
            set_contains_raw(b, a->members[i]->value, a->members[i]->len, a->members[i]->hash) != SET_TRUE) {
            return SET_FALSE;
        }
    }

    return SET_TRUE;
}

int set_is_superset(const Set *a, const Set *b) {
    return set_is_subset(b, a);
}

int set_is_subset_strict(const Set *a, const Set *b) {
    if (a == NULL || b == NULL || a->size >= b->size) {
        return SET_FALSE;
    }

    return set_is_subset(a, b);
}

char **set_to_array(const Set *set, uint64_t *size) {
    if (set == NULL || size == NULL) {
        return NULL;
    }

    /*
     * Порядок результата соответствует порядку бакетов, а не порядку вставки.
     */
    *size = (uint64_t)set->size;
    char **result = (char **)calloc(set->size + 1, sizeof(*result));
    if (result == NULL) {
        return NULL;
    }

    size_t out_index = 0;
    for (size_t i = 0; i < set->capacity; ++i) {
        if (set->members[i] != NULL) {
            size_t len = set->members[i]->len;
            result[out_index] = (char *)calloc(len + 1, sizeof(*result[out_index]));
            if (result[out_index] == NULL) {
                /*
                 * При частичной ошибке освобождаем уже созданные копии, чтобы
                 * вызывающий код не получил наполовину валидный массив.
                 */
                for (size_t j = 0; j < out_index; ++j) {
                    free(result[j]);
                }
                free(result);
                *size = 0;
                return NULL;
            }

            memcpy(result[out_index], set->members[i]->value, len);
            out_index++;
        }
    }

    return result;
}

int set_cmp(const Set *a, const Set *b) {
    if (a == NULL || b == NULL) {
        return SET_UNEQUAL;
    }

    /*
     * Если размеры различаются, большее множество может быть superset, но не
     * обязательно. Поэтому при равных размерах дополнительно проверяем
     * включение, чтобы отличить SET_EQUAL от SET_UNEQUAL.
     */
    if (a->size < b->size) {
        return SET_RIGHT_GREATER;
    }
    if (a->size > b->size) {
        return SET_LEFT_GREATER;
    }

    return set_is_subset(a, b) == SET_TRUE ? SET_EQUAL : SET_UNEQUAL;
}
