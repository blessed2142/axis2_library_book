/*
 * lib_mgmt_svc_skeleton.c — Бизнес-логика сервиса управления библиотекой
 *
 * Этот файл содержит:
 *   1. Реализацию состояния библиотеки (in-memory хранилище)
 *   2. Создание / освобождение скелетона сервиса (axis2_svc_skeleton_t)
 *   3. Обработчики всех операций сервиса:
 *        - addBook              — добавить книгу в каталог
 *        - getBookByISBN        — найти книгу по ISBN
 *        - searchBooksByAuthor  — найти книги по автору
 *        - borrowBook           — выдать книгу читателю
 *        - returnBook           — вернуть книгу в библиотеку
 *        - getBorrowedBooks     — получить список выданных книг
 *   4. Вспомогательные функции для работы с AXIOM XML
 *
 * АРХИТЕКТУРНАЯ РОЛЬ:
 *   Этот модуль реализует интерфейс axis2_svc_skeleton_t — стандартный
 *   способ реализации сервиса в Axis2/C. Скелетон (скелет) — это объект,
 *   который ядро Axis2 вызывает для обработки запроса.
 *
 *   Ключевые функции интерфейса:
 *     invoke()  — вызывается при поступлении SOAP-запроса; получает тело
 *                 запроса (первый дочерний элемент SOAP Body) и возвращает
 *                 узел ответа.
 *     on_fault()— вызывается при ошибке обработки
 *     init()    — инициализация сервиса (вызывается один раз при создании)
 *     free()    — освобождение ресурсов сервиса
 *
 *   Функция axis2_get_instance() — экспортируемая точка входа, через которую
 *   Axis2/C создаёт экземпляр скелетона.
 */

#include "lib_mgmt.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ctype.h>

/* =========================================================================
 * Forward-декларации статических обработчиков операций
 * ========================================================================= */
static axiom_node_t *handle_add_book(
    const axutil_env_t *env, axiom_node_t *payload, library_state_t *state);

static axiom_node_t *handle_get_book(
    const axutil_env_t *env, axiom_node_t *payload, library_state_t *state);

static axiom_node_t *handle_search_books_by_author(
    const axutil_env_t *env, axiom_node_t *payload, library_state_t *state);

static axiom_node_t *handle_borrow_book(
    const axutil_env_t *env, axiom_node_t *payload, library_state_t *state);

static axiom_node_t *handle_return_book(
    const axutil_env_t *env, axiom_node_t *payload, library_state_t *state);

static axiom_node_t *handle_get_borrowed_books(
    const axutil_env_t *env, axiom_node_t *payload, library_state_t *state);

/* =========================================================================
 * library_state: создание и освобождение in-memory хранилища
 * ========================================================================= */

/*
 * library_state_create() — создаёт состояние библиотеки.
 *
 * Выделяет память через аллокатор из env->allocator, что позволяет
 * Axis2/C отслеживать все выделения памяти централизованно.
 *
 * Хеш-таблица axutil_hash_make() использует строковые ключи (ISBN)
 * и хранит указатели на book_t.
 *
 * Массив axutil_array_list_create() хранит указатели на borrow_record_t.
 */
library_state_t *library_state_create(const axutil_env_t *env)
{
    /* Берём аллокатор из окружения Axis2 — это стандартный подход */
    axutil_allocator_t *allocator = env->allocator;

    library_state_t *state = (library_state_t *)
        AXIS2_MALLOC(allocator, sizeof(library_state_t));

    if (!state) return NULL;

    memset(state, 0, sizeof(library_state_t));

    /* Создаём хеш-таблицу: ключ — строка ISBN, значение — book_t* */
    state->books = axutil_hash_make((axutil_env_t *)env);
    if (!state->books) {
        AXIS2_FREE(allocator, state);
        return NULL;
    }

    /* Создаём динамический массив для записей выдачи */
    state->borrow_records = axutil_array_list_create(env, 0);
    if (!state->borrow_records) {
        axutil_hash_free(state->books, env);
        AXIS2_FREE(allocator, state);
        return NULL;
    }

    state->borrow_id_counter = 0;

    return state;
}

/*
 * library_state_free() — освобождает состояние библиотеки.
 *
 * Важно: сначала освобождаем ВЛОЖЕННЫЕ данные (книги, записи),
 * затем освобождаем контейнеры (hash, array), затем саму структуру.
 */
void library_state_free(library_state_t *state, const axutil_env_t *env)
{
    if (!state) return;

    axutil_allocator_t *allocator = env->allocator;

    /* Освобождаем все книги из хеш-таблицы */
    if (state->books) {
        axutil_hash_index_t *hi = NULL;
        /* Итерация по хеш-таблице: для каждой записи получаем ключ и значение */
        for (hi = axutil_hash_first(state->books, env);
             hi;
             hi = axutil_hash_next(env, hi))
        {
            void *val = NULL;
            axutil_hash_this(hi, NULL, NULL, &val);
            if (val) {
                book_t *book = (book_t *)val;
                /* Освобождаем строки внутри структуры книги */
                if (book->isbn)   AXIS2_FREE(allocator, book->isbn);
                if (book->title)  AXIS2_FREE(allocator, book->title);
                if (book->author) AXIS2_FREE(allocator, book->author);
                if (book->genre)  AXIS2_FREE(allocator, book->genre);
                AXIS2_FREE(allocator, book);
            }
        }
        axutil_hash_free(state->books, env);
    }

    /* Освобождаем все записи выдачи */
    if (state->borrow_records) {
        int i, size = axutil_array_list_size(state->borrow_records, env);
        for (i = 0; i < size; i++) {
            borrow_record_t *rec = (borrow_record_t *)
                axutil_array_list_get(state->borrow_records, env, i);
            if (rec) {
                if (rec->isbn)          AXIS2_FREE(allocator, rec->isbn);
                if (rec->borrower_name) AXIS2_FREE(allocator, rec->borrower_name);
                if (rec->borrow_date)   AXIS2_FREE(allocator, rec->borrow_date);
                AXIS2_FREE(allocator, rec);
            }
        }
        axutil_array_list_free(state->borrow_records, env);
    }

    AXIS2_FREE(allocator, state);
}

/* =========================================================================
 * Вспомогательные функции AXIOM XML
 * ========================================================================= */

/*
 * create_axiom_element() — создаёт AXIOM-элемент и добавляет его к родителю.
 *
 * Последовательность шагов:
 *   1. axiom_element_create() — создаёт элемент с указанным именем и namespace.
 *      Последний параметр &node — двойной указатель; функция заполняет его
 *      указателем на axiom_node_t, в который обёрнут элемент.
 *   2. При наличии текста axiom_element_set_text() задаёт текстовое содержимое.
 *   3. axiom_node_add_child() добавляет созданный узел как дочерний к parent.
 *      Если parent == NULL, элемент остаётся корневым.
 *
 * axiom_node_t — это «обёртка» вокруг различных типов узлов (элемент, текст, ...).
 * axiom_element_t — тип узла «XML-элемент».
 *
 * ВАЖНО: в Axis2/C 2.0.0 axiom_element_create() требует axiom_node_t**, а не
 * отдельно созданный узел. Функция сама создаст узел.
 */
static axiom_node_t *create_axiom_element(
    const axutil_env_t *env,
    axiom_node_t       *parent,
    const char         *localname,
    const char         *ns_uri,
    const char         *text)
{
    axiom_node_t    *node    = NULL;
    axiom_element_t *element = NULL;
    axiom_namespace_t *ns    = NULL;

    /* Создаём namespace для элемента, если указан URI */
    if (ns_uri) {
        ns = axiom_namespace_create(env, ns_uri, LIB_MGMT_PREFIX);
    }

    /*
     * Создаём элемент. Последний аргумент — &node — axiom_node_t, в который
     * будет обёрнут созданный элемент. Функция выделяет память под node
     * и связывает его с element.
     */
    element = axiom_element_create(env, parent, localname, ns, &node);

    if (!element) {
        if (ns) axiom_namespace_free(ns, env);
        return NULL;
    }

    /* Если задан текст — устанавливаем текстовое содержимое элемента */
    if (text) {
        axiom_element_set_text(element, env, text, node);
    }

    /* Если задан родитель — добавляем узел как дочерний */
    if (parent) {
        axiom_node_add_child(parent, env, node);
    }

    return node;
}

/*
 * get_child_text() — возвращает текст первого дочернего элемента с заданным именем.
 *
 * Алгоритм:
 *   1. axiom_node_get_first_child(parent) — получаем первый дочерний узел
 *   2. Идём по цепочке get_next_sibling(), пока не найдём элемент с нужным localname
 *   3. axiom_node_get_data_element(found_node) — извлекаем axiom_element_t из узла
 *   4. axiom_element_get_text() — получаем текст элемента
 */
static const char *get_child_text(
    const axutil_env_t *env,
    axiom_node_t       *parent,
    const char         *localname)
{
    if (!parent || !localname) return NULL;

    axiom_node_t *child = axiom_node_get_first_child(parent, env);

    while (child) {
        /* Проверяем, является ли узел элементом */
        if (axiom_node_get_node_type(child, env) == AXIOM_ELEMENT) {
            axiom_element_t *el = (axiom_element_t *)
                axiom_node_get_data_element(child, env);
            if (el) {
                const axis2_char_t *name = axiom_element_get_localname(el, env);
                if (name && strcmp(name, localname) == 0) {
                    return axiom_element_get_text(el, env, child);
                }
            }
        }
        /* Переходим к следующему sibling-узлу */
        child = axiom_node_get_next_sibling(child, env);
    }

    return NULL;
}

/*
 * create_fault_node() — создаёт узел SOAP Fault.
 *
 * Создаёт XML-структуру вида:
 *   <soapenv:Fault>
 *     <faultcode>Client</faultcode>
 *     <faultstring>описание ошибки</faultstring>
 *   </soapenv:Fault>
 *
 * Используется SOAP 1.1 namespace для совместимости.
 *
 * Эта функция возвращает УЗЕЛ (axiom_node_t*), который будет добавлен
 * в тело ответного SOAP-сообщения. Ядро Axis2/C распознает элемент Fault
 * и установит HTTP-статус 500.
 */
static axiom_node_t *create_fault_node_internal(
    const axutil_env_t *env,
    const char         *fault_code,
    const char         *fault_string)
{
    axiom_namespace_t *soap_ns = axiom_namespace_create(env,
        AXIOM_SOAP11_SOAP_ENVELOPE_NAMESPACE_URI,
        AXIOM_SOAP_DEFAULT_NAMESPACE_PREFIX);

    axiom_node_t *fault_node = NULL;
    axiom_element_create(env, NULL,
        AXIOM_SOAP_FAULT_LOCAL_NAME, soap_ns, &fault_node);

    /* Создаём <faultcode> внутри <Fault> */
    create_axiom_element(env, fault_node, "faultcode", NULL, fault_code);

    /* Создаём <faultstring> внутри <Fault> */
    create_axiom_element(env, fault_node, "faultstring", NULL, fault_string);

    return fault_node;
}

/* Публичные обёртки (реализуют сигнатуры из lib_mgmt.h) */

axiom_node_t *lib_mgmt_create_element(
    const axutil_env_t *env,
    axiom_node_t       *parent,
    const char         *localname,
    const char         *ns_uri,
    const char         *text)
{
    return create_axiom_element(env, parent, localname, ns_uri, text);
}

const char *lib_mgmt_get_child_text(
    const axutil_env_t *env,
    axiom_node_t       *parent,
    const char         *localname)
{
    return get_child_text(env, parent, localname);
}

axiom_node_t *lib_mgmt_create_fault_node(
    const axutil_env_t *env,
    const char         *fault_code,
    const char         *fault_string)
{
    return create_fault_node_internal(env, fault_code, fault_string);
}

/* =========================================================================
 * Скелетон сервиса: создание и освобождение
 * ========================================================================= */

/*
 * lib_mgmt_skeleton_free() — освобождает скелетон сервиса.
 *
 * Вызывается ядром Axis2/C, когда сервис больше не нужен.
 * Освобождает:
 *   - состояние библиотеки (library_state_t)
 *   - структуру ops скелетона
 *   - массив func_array
 *   - сам скелетон
 *
 * Параметры:
 *   svc_skeleton — указатель на скелетон (приведённый к void*)
 *   env          — окружение Axis2
 */
static int AXIS2_CALL
lib_mgmt_skeleton_free(axis2_svc_skeleton_t *svc_skeleton, const axutil_env_t *env)
{
    axis2_svc_skeleton_t *skel = (axis2_svc_skeleton_t *)svc_skeleton;
    if (!skel) return AXIS2_FAILURE;

    /*
     * В func_array[0] мы сохранили library_state_t* при создании скелетона.
     * Это НЕСТАНДАРТНЫЙ подход: func_array по документации хранит массив
     * указателей на функции операций. Мы используем первый элемент как
     * хранилище для состояния, поскольку в стандартной структуре
     * axis2_svc_skeleton_t нет поля user_data. Это допустимо для демонстрации;
     * в production-коде следует расширить структуру.
     */
    if (skel->func_array) {
        library_state_t *state = (library_state_t *)
            axutil_array_list_get(skel->func_array, env, 0);
        if (state) {
            library_state_free(state, env);
        }
        axutil_array_list_free(skel->func_array, env);
    }

    if (skel->ops) {
        AXIS2_FREE(env->allocator, skel->ops);
    }

    AXIS2_FREE(env->allocator, skel);

    return AXIS2_SUCCESS;
}

/*
 * lib_mgmt_skeleton_init() — инициализация скелетона сервиса.
 *
 * Вызывается ядром Axis2/C ОДИН РАЗ при создании сервиса.
 * Здесь можно выполнить начальную загрузку данных.
 */
static int AXIS2_CALL
lib_mgmt_skeleton_init(axis2_svc_skeleton_t *svc_skeleton, const axutil_env_t *env)
{
    (void)svc_skeleton;
    (void)env;
    return AXIS2_SUCCESS;
}

/*
 * lib_mgmt_skeleton_invoke() — обработка SOAP-запроса.
 *
 * ЭТО ГЛАВНАЯ ФУНКЦИЯ СЕРВИСА. Вызывается при каждом входящем запросе.
 *
 * Параметры:
 *   svc_skeleton — скелетон сервиса (через func_array получаем library_state_t)
 *   env          — окружение Axis2
 *   node         — ПЕРВЫЙ ДОЧЕРНИЙ ЭЛЕМЕНТ SOAP Body (тело запроса).
 *                  Например, для запроса addBook это будет узел <addBook>
 *                  со всеми дочерними элементами.
 *   msg_ctx      — контекст сообщения (содержит транспортную информацию,
 *                  SOAP-конверт и т.д.)
 *
 * Возвращает:
 *   axiom_node_t* — корневой элемент ответа, который будет вставлен в тело
 *   ответного SOAP-сообщения. Если возвращается элемент с именем "Fault",
 *   ядро Axis2/C формирует SOAP Fault.
 */
static axiom_node_t *AXIS2_CALL
lib_mgmt_skeleton_invoke(
    axis2_svc_skeleton_t *svc_skeleton,
    const axutil_env_t   *env,
    axiom_node_t         *node,
    axis2_msg_ctx_t      *msg_ctx)
{
    (void)msg_ctx;

    /* Извлекаем состояние библиотеки из первого элемента func_array */
    library_state_t *state = NULL;
    if (svc_skeleton->func_array) {
        state = (library_state_t *)
            axutil_array_list_get(svc_skeleton->func_array, env, 0);
    }

    if (!state) {
        return create_fault_node_internal(env,
            AXIOM_SOAP11_FAULT_CODE_RECEIVER,
            "Internal error: library state not initialized");
    }

    /* Делегируем бизнес-логике */
    return lib_mgmt_invoke_business_logic(env, node, state);
}

/*
 * lib_mgmt_skeleton_on_fault() — обработчик ошибок скелетона.
 *
 * Вызывается, если предыдущий вызов invoke() вернул ошибку.
 */
static axiom_node_t *AXIS2_CALL
lib_mgmt_skeleton_on_fault(
    axis2_svc_skeleton_t *svc_skeleton,
    const axutil_env_t   *env,
    axiom_node_t         *node)
{
    (void)svc_skeleton;
    (void)node;
    return create_fault_node_internal(env,
        AXIOM_SOAP11_FAULT_CODE_RECEIVER,
        "Service fault occurred");
}

/*
 * axis2_get_instance() — ЭКСПОРТИРУЕМАЯ точка входа скелетона.
 *
 * Axis2/C вызывает эту функцию для создания экземпляра скелетона сервиса.
 * Имя функции ЗАФИКСИРОВАНО: axis2_get_instance.
 *
 * Функция:
 *   1. Выделяет память под структуру axis2_svc_skeleton_t
 *   2. Выделяет и заполняет axis2_svc_skeleton_ops_t (таблицу виртуальных функций)
 *   3. Создаёт состояние библиотеки (library_state_t)
 *   4. Сохраняет состояние в func_array[0]
 *   5. Возвращает указатель на скелетон
 *
 * Возвращаемое значение:
 *   axis2_svc_skeleton_t* — готовый к использованию скелетон
 */
AXIS2_EXPORT axis2_svc_skeleton_t *AXIS2_CALL
axis2_get_instance(const axutil_env_t *env)
{
    axutil_allocator_t *allocator = env->allocator;

    /* Выделяем память под скелетон */
    axis2_svc_skeleton_t *skel = (axis2_svc_skeleton_t *)
        AXIS2_MALLOC(allocator, sizeof(axis2_svc_skeleton_t));
    if (!skel) return NULL;
    memset(skel, 0, sizeof(axis2_svc_skeleton_t));

    /* Выделяем и заполняем таблицу ops (аналог vtable в C) */
    skel->ops = (axis2_svc_skeleton_ops_t *)
        AXIS2_MALLOC(allocator, sizeof(axis2_svc_skeleton_ops_t));
    if (!skel->ops) {
        AXIS2_FREE(allocator, skel);
        return NULL;
    }
    memset(skel->ops, 0, sizeof(axis2_svc_skeleton_ops_t));

    /* Привязываем реализации к интерфейсу */
    skel->ops->invoke   = lib_mgmt_skeleton_invoke;
    skel->ops->on_fault = lib_mgmt_skeleton_on_fault;
    skel->ops->free     = lib_mgmt_skeleton_free;
    skel->ops->init     = lib_mgmt_skeleton_init;

    /* Создаём func_array — хранилище указателей на функции и данные */
    skel->func_array = axutil_array_list_create(env, 10);
    if (!skel->func_array) {
        AXIS2_FREE(allocator, skel->ops);
        AXIS2_FREE(allocator, skel);
        return NULL;
    }

    /* Создаём состояние библиотеки и сохраняем в func_array[0] */
    library_state_t *state = library_state_create(env);
    if (!state) {
        axutil_array_list_free(skel->func_array, env);
        AXIS2_FREE(allocator, skel->ops);
        AXIS2_FREE(allocator, skel);
        return NULL;
    }
    axutil_array_list_add(skel->func_array, env, state);

    return skel;
}

/* =========================================================================
 * ГЛАВНАЯ ФУНКЦИЯ: диспетчеризация операций
 * ========================================================================= */

/*
 * lib_mgmt_invoke_business_logic() — определяет операцию и вызывает обработчик.
 *
 * Входной параметр payload содержит корневой элемент запроса.
 * Например, для вызова addBook: <addBook xmlns="..."><isbn>...</isbn>...</addBook>
 *
 * Алгоритм:
 *   1. axiom_node_get_data_element() — получает axiom_element_t из узла
 *   2. axiom_element_get_localname() — получает локальное имя (например, "addBook")
 *   3. strcmp() выбирает нужную операцию
 *   4. Обработчик возвращает axiom_node_t* с ответом
 *
 * Каждый обработчик получает payload для извлечения параметров и state для
 * доступа к данным библиотеки.
 */
axiom_node_t *lib_mgmt_invoke_business_logic(
    const axutil_env_t *env,
    axiom_node_t       *payload,
    library_state_t    *state)
{
    if (!payload || !state) {
        return create_fault_node_internal(env,
            AXIOM_SOAP11_FAULT_CODE_SENDER,
            "Invalid request: empty payload or state");
    }

    /* Извлекаем axiom_element_t из axiom_node_t */
    if (axiom_node_get_node_type(payload, env) != AXIOM_ELEMENT) {
        return create_fault_node_internal(env,
            AXIOM_SOAP11_FAULT_CODE_SENDER,
            "Invalid request: root is not an XML element");
    }

    axiom_element_t *payload_el = (axiom_element_t *)
        axiom_node_get_data_element(payload, env);

    if (!payload_el) {
        return create_fault_node_internal(env,
            AXIOM_SOAP11_FAULT_CODE_SENDER,
            "Invalid request: no element data");
    }

    /*
     * axiom_element_get_localname() возвращает локальное имя элемента.
     * Например, для <addBook xmlns="..."> вернёт "addBook".
     */
    const axis2_char_t *op_name = axiom_element_get_localname(payload_el, env);

    if (!op_name) {
        return create_fault_node_internal(env,
            AXIOM_SOAP11_FAULT_CODE_SENDER,
            "Invalid request: element has no localname");
    }

    /* Диспетчеризация по имени операции */

    if (strcmp(op_name, "addBook") == 0)
        return handle_add_book(env, payload, state);

    if (strcmp(op_name, "getBookByISBN") == 0)
        return handle_get_book(env, payload, state);

    if (strcmp(op_name, "searchBooksByAuthor") == 0)
        return handle_search_books_by_author(env, payload, state);

    if (strcmp(op_name, "borrowBook") == 0)
        return handle_borrow_book(env, payload, state);

    if (strcmp(op_name, "returnBook") == 0)
        return handle_return_book(env, payload, state);

    if (strcmp(op_name, "getBorrowedBooks") == 0)
        return handle_get_borrowed_books(env, payload, state);

    /* Неизвестная операция */
    return create_fault_node_internal(env,
        AXIOM_SOAP11_FAULT_CODE_SENDER,
        "Unknown operation");
}

/* =========================================================================
 * ОБРАБОТЧИК addBook — добавить книгу в каталог
 * =========================================================================
 *
 * Входной XML (пример):
 *   <addBook xmlns="http://library.example.org">
 *     <isbn>978-5-8459-2079-9</isbn>
 *     <title>Язык программирования C</title>
 *     <author>Керниган, Ритчи</author>
 *     <year>2015</year>
 *     <genre>Программирование</genre>
 *     <copies>3</copies>
 *   </addBook>
 *
 * Выходной XML (успех):
 *   <addBookResponse xmlns="http://library.example.org">
 *     <result>success</result>
 *     <isbn>978-5-8459-2079-9</isbn>
 *   </addBookResponse>
 *
 * Коды ошибок (возвращаются через SOAP Fault):
 *   - Книга с таким ISBN уже существует
 *   - Некорректные данные (пустой ISBN, отрицательное количество копий)
 */
static axiom_node_t *handle_add_book(
    const axutil_env_t *env,
    axiom_node_t       *payload,
    library_state_t    *state)
{
    /* Извлекаем параметры из XML */
    const char *isbn   = get_child_text(env, payload, "isbn");
    const char *title  = get_child_text(env, payload, "title");
    const char *author = get_child_text(env, payload, "author");
    const char *year_str = get_child_text(env, payload, "year");
    const char *genre  = get_child_text(env, payload, "genre");
    const char *copies_str = get_child_text(env, payload, "copies");

    /* Валидация */
    if (!isbn || strlen(isbn) == 0) {
        return create_fault_node_internal(env,
            AXIOM_SOAP11_FAULT_CODE_SENDER, "ISBN is required");
    }
    if (!title) {
        return create_fault_node_internal(env,
            AXIOM_SOAP11_FAULT_CODE_SENDER, "Title is required");
    }

    /* Проверяем, нет ли уже книги с таким ISBN в хеш-таблице */
    if (axutil_hash_get(state->books, isbn, AXIS2_HASH_KEY_STRING)) {
        return create_fault_node_internal(env,
            AXIOM_SOAP11_FAULT_CODE_SENDER, "Book with this ISBN already exists");
    }

    int year = year_str ? atoi(year_str) : 0;
    int copies = copies_str ? atoi(copies_str) : 1;
    if (copies < 1) copies = 1;

    /* Создаём структуру книги */
    axutil_allocator_t *allocator = env->allocator;
    book_t *book = (book_t *)AXIS2_MALLOC(allocator, sizeof(book_t));
    memset(book, 0, sizeof(book_t));

    /* Копируем строки (владеем памятью) */
    book->isbn   = strdup(isbn);
    book->title  = strdup(title);
    book->author = author ? strdup(author) : strdup("");
    book->year   = year;
    book->genre  = genre ? strdup(genre) : strdup("");
    book->total_copies    = copies;
    book->available_copies = copies;

    /* Добавляем книгу в хеш-таблицу: ключ — ISBN, значение — book_t* */
    axutil_hash_set(state->books, book->isbn, AXIS2_HASH_KEY_STRING, book);

    /* Формируем ответ */
    axiom_node_t *resp = NULL;
    axiom_element_t *resp_el = axiom_element_create(env, NULL,
        "addBookResponse", NULL, &resp);

    /* Создаём namespaces для ответа */
    axiom_namespace_t *ns = axiom_namespace_create(env, LIB_MGMT_NS, LIB_MGMT_PREFIX);
    axiom_element_declare_namespace(resp_el, env, resp, ns);

    create_axiom_element(env, resp, "result", LIB_MGMT_NS, "success");
    create_axiom_element(env, resp, "isbn",   LIB_MGMT_NS, isbn);

    return resp;
}

/* =========================================================================
 * ОБРАБОТЧИК getBookByISBN — найти книгу по ISBN
 * =========================================================================
 *
 * Входной XML:
 *   <getBookByISBN xmlns="http://library.example.org">
 *     <isbn>978-5-8459-2079-9</isbn>
 *   </getBookByISBN>
 *
 * Выходной XML (успех):
 *   <getBookByISBNResponse xmlns="http://library.example.org">
 *     <book>
 *       <isbn>...</isbn>
 *       <title>...</title>
 *       <author>...</author>
 *       <year>...</year>
 *       <genre>...</genre>
 *       <availableCopies>3</availableCopies>
 *       <totalCopies>3</totalCopies>
 *     </book>
 *   </getBookByISBNResponse>
 */
static axiom_node_t *handle_get_book(
    const axutil_env_t *env,
    axiom_node_t       *payload,
    library_state_t    *state)
{
    const char *isbn = get_child_text(env, payload, "isbn");

    if (!isbn || strlen(isbn) == 0) {
        return create_fault_node_internal(env,
            AXIOM_SOAP11_FAULT_CODE_SENDER, "ISBN is required");
    }

    /* Ищем книгу в хеш-таблице */
    book_t *book = (book_t *)axutil_hash_get(state->books, isbn, AXIS2_HASH_KEY_STRING);

    if (!book) {
        return create_fault_node_internal(env,
            AXIOM_SOAP11_FAULT_CODE_SENDER, "Book not found");
    }

    /* Строим ответ */
    axiom_node_t *resp = NULL;
    axiom_element_t *resp_el = axiom_element_create(env, NULL,
        "getBookByISBNResponse", NULL, &resp);
    axiom_namespace_t *ns = axiom_namespace_create(env, LIB_MGMT_NS, LIB_MGMT_PREFIX);
    axiom_element_declare_namespace(resp_el, env, resp, ns);

    axiom_node_t *book_node = create_axiom_element(env, resp, "book", LIB_MGMT_NS, NULL);

    create_axiom_element(env, book_node, "isbn",            LIB_MGMT_NS, book->isbn);
    create_axiom_element(env, book_node, "title",           LIB_MGMT_NS, book->title);
    create_axiom_element(env, book_node, "author",          LIB_MGMT_NS, book->author);

    char year_buf[16];
    snprintf(year_buf, sizeof(year_buf), "%d", book->year);
    create_axiom_element(env, book_node, "year",            LIB_MGMT_NS, year_buf);
    create_axiom_element(env, book_node, "genre",           LIB_MGMT_NS, book->genre);

    char avail_buf[16], total_buf[16];
    snprintf(avail_buf, sizeof(avail_buf), "%d", book->available_copies);
    snprintf(total_buf, sizeof(total_buf), "%d", book->total_copies);
    create_axiom_element(env, book_node, "availableCopies", LIB_MGMT_NS, avail_buf);
    create_axiom_element(env, book_node, "totalCopies",     LIB_MGMT_NS, total_buf);

    return resp;
}

/* =========================================================================
 * ОБРАБОТЧИК searchBooksByAuthor — поиск книг по автору
 * =========================================================================
 *
 * Входной XML:
 *   <searchBooksByAuthor xmlns="http://library.example.org">
 *     <author>Керниган</author>
 *   </searchBooksByAuthor>
 *
 * Выходной XML:
 *   <searchBooksByAuthorResponse xmlns="http://library.example.org">
 *     <books>
 *       <book>...</book>
 *       <book>...</book>
 *     </books>
 *   </searchBooksByAuthorResponse>
 *
 * Поиск: проверяет всех авторов в хеш-таблице; если имя автора содержит
 * подстроку из запроса (case-insensitive), книга включается в результаты.
 */
static axiom_node_t *handle_search_books_by_author(
    const axutil_env_t *env,
    axiom_node_t       *payload,
    library_state_t    *state)
{
    const char *author_query = get_child_text(env, payload, "author");

    if (!author_query || strlen(author_query) == 0) {
        return create_fault_node_internal(env,
            AXIOM_SOAP11_FAULT_CODE_SENDER, "Author name is required");
    }

    /* Строим ответ */
    axiom_node_t *resp = NULL;
    axiom_element_t *resp_el = axiom_element_create(env, NULL,
        "searchBooksByAuthorResponse", NULL, &resp);
    axiom_namespace_t *ns = axiom_namespace_create(env, LIB_MGMT_NS, LIB_MGMT_PREFIX);
    axiom_element_declare_namespace(resp_el, env, resp, ns);

    axiom_node_t *books_node = create_axiom_element(env, resp, "books", LIB_MGMT_NS, NULL);

    /*
     * Итерация по всем книгам в хеш-таблице.
     * axutil_hash_first() / axutil_hash_next() — стандартный паттерн итерации.
     * axutil_hash_this() возвращает ключ, длину ключа и значение текущей записи.
     */
    axutil_hash_index_t *hi = NULL;
    int found_count = 0;
    char count_buf[16];

    for (hi = axutil_hash_first(state->books, env);
         hi;
         hi = axutil_hash_next(env, hi))
    {
        void *val = NULL;
        axutil_hash_this(hi, NULL, NULL, &val);
        if (!val) continue;

        book_t *book = (book_t *)val;

        /*
         * Поиск подстроки в имени автора (case-insensitive).
         * Так как strcasestr() — нестандартное расширение GNU,
         * используем портативный ручной поиск с посимвольным сравнением
         * через tolower().
         */
        int matched = 0;
        if (book->author) {
            const char *haystack = book->author;
            const char *needle   = author_query;
            int haystack_len     = (int)strlen(haystack);
            int needle_len       = (int)strlen(needle);

            for (int pos = 0; pos <= haystack_len - needle_len && !matched; pos++) {
                int j;
                for (j = 0; j < needle_len; j++) {
                    if (tolower((unsigned char)haystack[pos + j]) !=
                        tolower((unsigned char)needle[j]))
                        break;
                }
                if (j == needle_len) matched = 1;
            }
            if (!matched) {
                /* Также ищем по фамилии (текст до запятой в поле author) */
                for (int pos = 0; pos < haystack_len && !matched; pos++) {
                    if (haystack[pos] == ',') break;
                    int j;
                    for (j = 0; j < needle_len && (pos + j) < haystack_len; j++) {
                        if (tolower((unsigned char)haystack[pos + j]) !=
                            tolower((unsigned char)needle[j]))
                            break;
                    }
                    if (j == needle_len) matched = 1;
                }
            }
        }

        if (matched) {
            axiom_node_t *book_node = create_axiom_element(env, books_node, "book", LIB_MGMT_NS, NULL);

            create_axiom_element(env, book_node, "isbn",            LIB_MGMT_NS, book->isbn);
            create_axiom_element(env, book_node, "title",           LIB_MGMT_NS, book->title);
            create_axiom_element(env, book_node, "author",          LIB_MGMT_NS, book->author);

            char year_buf[16];
            snprintf(year_buf, sizeof(year_buf), "%d", book->year);
            create_axiom_element(env, book_node, "year",            LIB_MGMT_NS, year_buf);
            create_axiom_element(env, book_node, "genre",           LIB_MGMT_NS, book->genre);

            char avail_buf[16];
            snprintf(avail_buf, sizeof(avail_buf), "%d", book->available_copies);
            create_axiom_element(env, book_node, "availableCopies", LIB_MGMT_NS, avail_buf);

            found_count++;
        }
    }

    snprintf(count_buf, sizeof(count_buf), "%d", found_count);
    create_axiom_element(env, resp, "count", LIB_MGMT_NS, count_buf);

    return resp;
}

/* =========================================================================
 * ОБРАБОТЧИК borrowBook — выдать книгу читателю
 * =========================================================================
 *
 * Входной XML:
 *   <borrowBook xmlns="http://library.example.org">
 *     <isbn>978-5-8459-2079-9</isbn>
 *     <borrowerName>Иванов И.И.</borrowerName>
 *   </borrowBook>
 *
 * Выходной XML:
 *   <borrowBookResponse xmlns="http://library.example.org">
 *     <result>success</result>
 *     <borrowId>1</borrowId>
 *     <dueDate>2026-06-01</dueDate>
 *   </borrowBookResponse>
 *
 * Алгоритм:
 *   1. Найти книгу по ISBN
 *   2. Проверить available_copies > 0
 *   3. Уменьшить available_copies
 *   4. Создать запись borrow_record_t и добавить в массив
 *   5. Вернуть ответ с ID записи и датой возврата (+30 дней)
 */
static axiom_node_t *handle_borrow_book(
    const axutil_env_t *env,
    axiom_node_t       *payload,
    library_state_t    *state)
{
    const char *isbn          = get_child_text(env, payload, "isbn");
    const char *borrower_name = get_child_text(env, payload, "borrowerName");

    if (!isbn || strlen(isbn) == 0) {
        return create_fault_node_internal(env,
            AXIOM_SOAP11_FAULT_CODE_SENDER, "ISBN is required");
    }
    if (!borrower_name || strlen(borrower_name) == 0) {
        return create_fault_node_internal(env,
            AXIOM_SOAP11_FAULT_CODE_SENDER, "Borrower name is required");
    }

    /* Ищем книгу */
    book_t *book = (book_t *)axutil_hash_get(state->books, isbn, AXIS2_HASH_KEY_STRING);
    if (!book) {
        return create_fault_node_internal(env,
            AXIOM_SOAP11_FAULT_CODE_SENDER, "Book not found");
    }

    /* Проверяем доступность */
    if (book->available_copies <= 0) {
        return create_fault_node_internal(env,
            AXIOM_SOAP11_FAULT_CODE_SENDER, "No copies available for borrowing");
    }

    /* Уменьшаем счётчик доступных копий */
    book->available_copies--;

    /* Создаём запись о выдаче */
    axutil_allocator_t *allocator = env->allocator;
    borrow_record_t *rec = (borrow_record_t *)AXIS2_MALLOC(allocator, sizeof(borrow_record_t));
    memset(rec, 0, sizeof(borrow_record_t));

    rec->isbn          = strdup(isbn);
    rec->borrower_name = strdup(borrower_name);

    /* Формируем дату выдачи (текущая) */
    time_t now = time(NULL);
    char date_buf[32];
    strftime(date_buf, sizeof(date_buf), "%Y-%m-%d", localtime(&now));
    rec->borrow_date = strdup(date_buf);

    /* Добавляем запись в массив */
    axutil_array_list_add(state->borrow_records, env, rec);
    state->borrow_id_counter++;
    int borrow_id = state->borrow_id_counter;

    /* Формируем ответ */
    axiom_node_t *resp = NULL;
    axiom_element_t *resp_el = axiom_element_create(env, NULL,
        "borrowBookResponse", NULL, &resp);
    axiom_namespace_t *ns = axiom_namespace_create(env, LIB_MGMT_NS, LIB_MGMT_PREFIX);
    axiom_element_declare_namespace(resp_el, env, resp, ns);

    create_axiom_element(env, resp, "result", LIB_MGMT_NS, "success");

    char id_buf[16];
    snprintf(id_buf, sizeof(id_buf), "%d", borrow_id);
    create_axiom_element(env, resp, "borrowId", LIB_MGMT_NS, id_buf);
    create_axiom_element(env, resp, "borrowDate", LIB_MGMT_NS, date_buf);

    /* Вычисляем дату возврата (+30 дней от текущей) */
    time_t due = now + 30 * 24 * 3600;
    char due_buf[32];
    strftime(due_buf, sizeof(due_buf), "%Y-%m-%d", localtime(&due));
    create_axiom_element(env, resp, "dueDate", LIB_MGMT_NS, due_buf);

    return resp;
}

/* =========================================================================
 * ОБРАБОТЧИК returnBook — вернуть книгу в библиотеку
 * =========================================================================
 *
 * Входной XML:
 *   <returnBook xmlns="http://library.example.org">
 *     <isbn>978-5-8459-2079-9</isbn>
 *     <borrowerName>Иванов И.И.</borrowerName>
 *   </returnBook>
 *
 * Выходной XML:
 *   <returnBookResponse xmlns="http://library.example.org">
 *     <result>success</result>
 *   </returnBookResponse>
 *
 * Алгоритм:
 *   1. Найти книгу по ISBN
 *   2. Найти запись о выдаче по ISBN и borrower_name
 *   3. Увеличить available_copies
 *   4. Удалить запись о выдаче
 */
static axiom_node_t *handle_return_book(
    const axutil_env_t *env,
    axiom_node_t       *payload,
    library_state_t    *state)
{
    const char *isbn          = get_child_text(env, payload, "isbn");
    const char *borrower_name = get_child_text(env, payload, "borrowerName");

    if (!isbn || strlen(isbn) == 0) {
        return create_fault_node_internal(env,
            AXIOM_SOAP11_FAULT_CODE_SENDER, "ISBN is required");
    }

    /* Ищем книгу */
    book_t *book = (book_t *)axutil_hash_get(state->books, isbn, AXIS2_HASH_KEY_STRING);
    if (!book) {
        return create_fault_node_internal(env,
            AXIOM_SOAP11_FAULT_CODE_SENDER, "Book not found");
    }

    /* Ищем запись о выдаче */
    int i, size = axutil_array_list_size(state->borrow_records, env);
    int found = 0;

    for (i = 0; i < size; i++) {
        borrow_record_t *rec = (borrow_record_t *)
            axutil_array_list_get(state->borrow_records, env, i);
        if (rec && strcmp(rec->isbn, isbn) == 0) {
            /* Если borrower_name указан, проверяем совпадение */
            if (borrower_name && strlen(borrower_name) > 0) {
                if (strcmp(rec->borrower_name, borrower_name) != 0) continue;
            }
            /* Возвращаем книгу */
            book->available_copies++;
            /* Удаляем запись из массива (сдвигаем) */
            axutil_array_list_remove(state->borrow_records, env, i);
            /* Освобождаем память записи */
            axutil_allocator_t *allocator = env->allocator;
            if (rec->isbn)          AXIS2_FREE(allocator, rec->isbn);
            if (rec->borrower_name) AXIS2_FREE(allocator, rec->borrower_name);
            if (rec->borrow_date)   AXIS2_FREE(allocator, rec->borrow_date);
            AXIS2_FREE(allocator, rec);
            found = 1;
            break;
        }
    }

    if (!found) {
        return create_fault_node_internal(env,
            AXIOM_SOAP11_FAULT_CODE_SENDER, "Borrow record not found");
    }

    /* Формируем ответ */
    axiom_node_t *resp = NULL;
    axiom_element_t *resp_el = axiom_element_create(env, NULL,
        "returnBookResponse", NULL, &resp);
    axiom_namespace_t *ns = axiom_namespace_create(env, LIB_MGMT_NS, LIB_MGMT_PREFIX);
    axiom_element_declare_namespace(resp_el, env, resp, ns);

    create_axiom_element(env, resp, "result", LIB_MGMT_NS, "success");

    return resp;
}

/* =========================================================================
 * ОБРАБОТЧИК getBorrowedBooks — получить список выданных книг
 * =========================================================================
 *
 * Входной XML:
 *   <getBorrowedBooks xmlns="http://library.example.org"/>
 *
 * Выходной XML:
 *   <getBorrowedBooksResponse xmlns="http://library.example.org">
 *     <borrowedBooks>
 *       <record>
 *         <isbn>...</isbn>
 *         <borrowerName>...</borrowerName>
 *         <borrowDate>...</borrowDate>
 *       </record>
 *       ...
 *     </borrowedBooks>
 *   </getBorrowedBooksResponse>
 */
static axiom_node_t *handle_get_borrowed_books(
    const axutil_env_t *env,
    axiom_node_t       *payload,
    library_state_t    *state)
{
    (void)payload;

    axiom_node_t *resp = NULL;
    axiom_element_t *resp_el = axiom_element_create(env, NULL,
        "getBorrowedBooksResponse", NULL, &resp);
    axiom_namespace_t *ns = axiom_namespace_create(env, LIB_MGMT_NS, LIB_MGMT_PREFIX);
    axiom_element_declare_namespace(resp_el, env, resp, ns);

    axiom_node_t *list_node = create_axiom_element(env, resp, "borrowedBooks", LIB_MGMT_NS, NULL);

    int i, size = axutil_array_list_size(state->borrow_records, env);

    for (i = 0; i < size; i++) {
        borrow_record_t *rec = (borrow_record_t *)
            axutil_array_list_get(state->borrow_records, env, i);
        if (!rec) continue;

        axiom_node_t *rec_node = create_axiom_element(env, list_node, "record", LIB_MGMT_NS, NULL);
        create_axiom_element(env, rec_node, "isbn",          LIB_MGMT_NS, rec->isbn);
        create_axiom_element(env, rec_node, "borrowerName",  LIB_MGMT_NS, rec->borrower_name);
        create_axiom_element(env, rec_node, "borrowDate",    LIB_MGMT_NS, rec->borrow_date);
    }

    char count_buf[16];
    snprintf(count_buf, sizeof(count_buf), "%d", size);
    create_axiom_element(env, resp, "count", LIB_MGMT_NS, count_buf);

    return resp;
}
