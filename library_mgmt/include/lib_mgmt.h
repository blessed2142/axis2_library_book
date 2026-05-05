/*
 * lib_mgmt.h — библиотека управления книгами (Library Management System)
 *
 * Общий заголовочный файл проекта. Здесь объявлены:
 *   - Структуры данных предметной области (книга, запись о выдаче)
 *   - Состояние библиотеки (in-memory хранилище)
 *   - Сигнатуры вспомогательных функций для работы с AXIOM XML
 *   - Константы пространств имён SOAP
 *
 * Подключает все необходимые заголовки Axis2/C 2.0.0:
 *   - axis2_svc_skeleton.h  — интерфейс скелетона сервиса (invoke/on_fault/free/init)
 *   - axiom_node.h           — узел AXIOM-дерева (XML Object Model)
 *   - axiom_element.h        — элемент XML
 *   - axiom_namespace.h      — пространство имён XML
 *   - axiom_soap_envelope.h  — SOAP-конверт
 *   - axiom_soap_body.h      — тело SOAP-сообщения
 *   - axiom_soap_const.h     — константы SOAP (AXIOM_SOAP11, AXIOM_SOAP12, URI)
 *   - axutil_env.h           — окружение Axis2 (аллокатор, ошибки, логирование)
 *   - axutil_hash.h          — хеш-таблица (для хранения книг по ISBN)
 *   - axutil_array_list.h    — динамический массив (для списка записей о выдаче)
 *   - axutil_qname.h         — квалифицированное имя (namespace + localname)
 *   - axutil_string.h        — строка Axis2
 */
#ifndef LIB_MGMT_H
#define LIB_MGMT_H

#ifdef __cplusplus
extern "C" {
#endif

#include <axis2_svc_skeleton.h>
#include <axis2_msg_recv.h>
#include <axis2_msg_ctx.h>
#include <axiom_node.h>
#include <axiom_element.h>
#include <axiom_namespace.h>
#include <axiom_soap_envelope.h>
#include <axiom_soap_body.h>
#include <axiom_soap_const.h>
#include <axutil_env.h>
#include <axutil_allocator.h>
#include <axutil_hash.h>
#include <axutil_array_list.h>
#include <axutil_qname.h>
#include <axutil_string.h>
#include <axutil_error.h>

/* =========================================================================
 * Константы пространства имён сервиса
 * ========================================================================= */

#define LIB_MGMT_NS     "http://library.example.org"
#define LIB_MGMT_PREFIX "lib"

/* =========================================================================
 * Структуры данных предметной области
 * ========================================================================= */

/*
 * book_t — описание книги в библиотечном каталоге.
 *
 * Поля:
 *   isbn            — уникальный идентификатор книги (ISBN, ключ в хеш-таблице)
 *   title           — название книги
 *   author          — автор
 *   year            — год издания
 *   genre           — жанр
 *   total_copies    — общее количество экземпляров в библиотеке
 *   available_copies — количество доступных (не выданных) экземпляров
 */
typedef struct {
    char *isbn;
    char *title;
    char *author;
    int   year;
    char *genre;
    int   total_copies;
    int   available_copies;
} book_t;

/*
 * borrow_record_t — запись о выдаче книги читателю.
 *
 * Поля:
 *   isbn          — ISBN выданной книги
 *   borrower_name — имя читателя
 *   borrow_date   — дата выдачи (строка в формате "YYYY-MM-DD")
 */
typedef struct {
    char *isbn;
    char *borrower_name;
    char *borrow_date;
} borrow_record_t;

/*
 * library_state_t — состояние библиотеки (in-memory хранилище).
 *
 * В реальном приложении здесь могла бы быть БД; для демонстрации все данные
 * хранятся в хеш-таблице и динамическом массиве.
 *
 * Структура создаётся один раз при старте сервера (scope = application)
 * и разделяется всеми запросами.
 *
 * Поля:
 *   books             — axutil_hash_t: ключ ISBN (char*) → значение book_t*
 *   borrow_records    — axutil_array_list_t: список borrow_record_t*
 *   borrow_id_counter — счётчик для генерации ID записей выдачи
 */
typedef struct {
    axutil_hash_t        *books;
    axutil_array_list_t  *borrow_records;
    int                   borrow_id_counter;
} library_state_t;

/* =========================================================================
 * Функции жизненного цикла состояния библиотеки
 * ========================================================================= */

/*
 * library_state_create() — создаёт и инициализирует состояние библиотеки.
 *
 * Выделяет память под структуру library_state_t, создаёт пустую хеш-таблицу
 * книг и пустой список записей выдачи.
 *
 * Параметры:
 *   env — окружение Axis2 (предоставляет аллокатор памяти)
 *
 * Возвращает:
 *   Указатель на library_state_t. Память нужно освободить через library_state_free().
 */
library_state_t *library_state_create(const axutil_env_t *env);

/*
 * library_state_free() — освобождает состояние библиотеки и все вложенные данные.
 *
 * Проходит по хеш-таблице книг и освобождает каждую book_t,
 * затем освобождает все borrow_record_t из массива,
 * затем освобождает саму структуру library_state_t.
 *
 * Параметры:
 *   state — состояние библиотеки для освобождения
 *   env   — окружение Axis2
 */
void library_state_free(library_state_t *state, const axutil_env_t *env);

/* =========================================================================
 * Вспомогательные функции для работы с AXIOM XML
 * ========================================================================= */

/*
 * lib_mgmt_create_element() — создаёт элемент AXIOM с опциональным текстом.
 *
 * Упрощает создание XML-элементов: создаёт axiom_element_t, задаёт локальное имя,
 * пространство имён и текстовое содержимое, добавляет как дочерний узел к parent.
 *
 * Параметры:
 *   env       — окружение Axis2
 *   parent    — родительский axiom_node_t (может быть NULL — тогда элемент
 *               создаётся как корень)
 *   localname — локальное имя элемента (например, "isbn", "title")
 *   ns_uri    — URI пространства имён (например, LIB_MGMT_NS)
 *   text      — текстовое содержимое элемента (может быть NULL)
 *
 * Возвращает:
 *   Указатель на axiom_node_t созданного элемента.
 *
 * Пример использования:
 *   axiom_node_t *isbn = lib_mgmt_create_element(env, parent, "isbn", LIB_MGMT_NS, "123-456");
 */
axiom_node_t *lib_mgmt_create_element(
    const axutil_env_t *env,
    axiom_node_t       *parent,
    const char         *localname,
    const char         *ns_uri,
    const char         *text);

/*
 * lib_mgmt_get_child_text() — извлекает текстовое содержимое дочернего элемента.
 *
 * Находит первый дочерний элемент с заданным локальным именем и возвращает его
 * текстовое содержимое (результат axiom_element_get_text()).
 *
 * Параметры:
 *   env       — окружение Axis2
 *   parent    — родительский узел, среди детей которого ищем
 *   localname — локальное имя искомого дочернего элемента
 *
 * Возвращает:
 *   Строку с текстовым содержимым или NULL, если элемент не найден.
 */
const char *lib_mgmt_get_child_text(
    const axutil_env_t *env,
    axiom_node_t       *parent,
    const char         *localname);

/*
 * lib_mgmt_create_fault_node() — создаёт узел SOAP Fault для возврата ошибки.
 *
 * Формирует XML-элемент <soapenv:Fault> с указанным кодом и описанием ошибки.
 * Для SOAP 1.1 формируются элементы <faultcode> и <faultstring>.
 *
 * Параметры:
 *   env         — окружение Axis2
 *   fault_code  — код ошибки (например, AXIOM_SOAP11_FAULT_CODE_SENDER)
 *   fault_string — описание ошибки
 *
 * Возвращает:
 *   axiom_node_t* с элементом Fault.
 */
axiom_node_t *lib_mgmt_create_fault_node(
    const axutil_env_t *env,
    const char         *fault_code,
    const char         *fault_string);

/* =========================================================================
 * Сигнатура главной функции бизнес-логики
 * ========================================================================= */

/*
 * axis2_get_instance() — экспортируемая точка входа для создания скелетона.
 * Вызывается сервером для получения готового скелетона с бизнес-логикой.
 */
axis2_svc_skeleton_t *axis2_get_instance(const axutil_env_t *env);

/*
 * lib_mgmt_invoke_business_logic() — точка входа в бизнес-логику сервиса.
 *
 * Вызывается скелетоном сервиса или приёмником сообщений при поступлении
 * SOAP-запроса. Определяет операцию по имени корневого элемента тела запроса,
 * делегирует обработку соответствующему обработчику и возвращает XML-ответ.
 *
 * Может вызываться напрямую из функции invoke скелетона axis2_svc_skeleton_t.
 *
 * Параметры:
 *   env     — окружение Axis2
 *   payload — первый дочерний элемент тела SOAP (например, <addBook>)
 *   state   — состояние библиотеки (in-memory данные)
 *
 * Возвращает:
 *   axiom_node_t* с корневым элементом ответа (например, <addBookResponse>)
 *   или узлом SOAP Fault в случае ошибки.
 */
axiom_node_t *lib_mgmt_invoke_business_logic(
    const axutil_env_t *env,
    axiom_node_t       *payload,
    library_state_t     *state);

#ifdef __cplusplus
}
#endif

#endif /* LIB_MGMT_H */
