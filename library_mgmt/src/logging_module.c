/*
 * logging_module.c — Пользовательский модуль логирования Axis2/C
 *
 * Этот файл демонстрирует создание МОДУЛЯ (module) и ОБРАБОТЧИКА (handler)
 * в Axis2/C 2.0.0.
 *
 * ======================================================================
 * АРХИТЕКТУРНАЯ РОЛЬ МОДУЛЕЙ И ОБРАБОТЧИКОВ
 * ======================================================================
 *
 * МОДУЛЬ (axis2_module_t) — это расширение ядра Axis2/C, реализованное
 * как разделяемая библиотека (.so). Модуль предоставляет один или несколько
 * обработчиков (handlers), которые могут быть вставлены в фазы (phases)
 * потока выполнения сообщений.
 *
 * Жизненный цикл модуля:
 *   1. init()                          — инициализация модуля при загрузке
 *   2. fill_handler_create_func_map()  — заполнение карты фабрик обработчиков
 *   3. [ядро вызывает фабрики для создания экземпляров обработчиков]
 *   4. shutdown()                      — завершение работы модуля
 *
 * ОБРАБОТЧИК (axis2_handler_t) — минимальная единица выполнения в ядре.
 * Обработчик реализует функцию invoke(), которая вызывается при прохождении
 * сообщения через соответствующую фазу.
 *
 * Обработчики ВСТАВЛЯЮТСЯ в фазы согласно phaseRule, заданным в axis2.xml
 * или через phase_resolver:
 *   - phaseFirst / phaseLast  — первый/последний в фазе
 *   - before / after           — перед/после указанного обработчика
 *   - anywhere                 — в любое место фазы
 *
 * ======================================================================
 * ЧТО ДЕЛАЕТ ЭТОТ МОДУЛЬ
 * ======================================================================
 *
 * LoggingModule добавляет обработчик LogHandler, который:
 *   1. Перехватывает ВХОДЯЩИЕ сообщения (InFlow) на фазе Transport
 *   2. Перехватывает ИСХОДЯЩИЕ сообщения (OutFlow) на фазе MessageOut
 *   3. Выводит в stdout: направление потока, имя сервиса, имя операции,
 *      SOAP Action и статус обработки
 *
 * Это позволяет отслеживать весь трафик через сервис в реальном времени.
 *
 * Обработчик НЕ модифицирует сообщение — только читает и логирует.
 * Это паттерн «наблюдатель» (observer) в конвейере обработки Axis2/C.
 */

#include <axis2_module.h>
#include <axis2_module_desc.h>
#include <axis2_handler.h>
#include <axis2_handler_desc.h>
#include <axis2_msg_ctx.h>
#include <axis2_conf_ctx.h>
#include <axis2_conf.h>
#include <axis2_svc.h>
#include <axis2_op.h>
#include <axiom_soap_envelope.h>
#include <axiom_soap_body.h>
#include <axutil_env.h>
#include <axutil_string.h>
#include <axutil_hash.h>
#include <axutil_qname.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* =========================================================================
 * ОБРАБОТЧИК LOGGING HANDLER
 * ========================================================================= */

/*
 * log_handler_invoke() — функция, вызываемая ядром при прохождении сообщения.
 *
 * Сигнатура:
 *   axis2_status_t (*invoke)(axis2_handler_t *, const axutil_env_t *, axis2_msg_ctx_t *)
 *
 * Параметры:
 *   handler — экземпляр обработчика
 *   env     — окружение Axis2
 *   msg_ctx — контекст сообщения (содержит ВСЮ информацию о текущем запросе/ответе)
 *
 * ЧТО МОЖНО ИЗВЛЕЧЬ ИЗ msg_ctx:
 *   - axis2_msg_ctx_get_soap_envelope()  — SOAP-конверт (запрос или ответ)
 *   - axis2_msg_ctx_get_svc(msg_ctx, env)— сервис, обрабатывающий сообщение
 *   - axis2_msg_ctx_get_op(msg_ctx, env) — операция сервиса
 *   - axis2_msg_ctx_get_paused_phase()   — фаза, на которой обработка приостановлена
 *   - axis2_msg_ctx_get_wsa_action()     — WS-Addressing Action
 *   - axis2_msg_ctx_get_flow()           — направление потока (InFlow/OutFlow/...)
 *
 * ВОЗВРАЩАЕМОЕ ЗНАЧЕНИЕ:
 *   AXIS2_SUCCESS — продолжить обработку в цепочке
 *   AXIS2_FAILURE — прервать обработку (сообщение НЕ будет доставлено сервису)
 */
static axis2_status_t AXIS2_CALL
log_handler_invoke(
    axis2_handler_t   *handler,
    const axutil_env_t *env,
    axis2_msg_ctx_t   *msg_ctx)
{
    (void)handler;

    /*
     * Получаем направление потока.
     * axis2_msg_ctx_get_flow() возвращает одно из значений:
     *   AXIS2_IN_FLOW (1)       — входящий поток (запрос)
     *   AXIS2_OUT_FLOW (2)      — исходящий поток (ответ)
     *   AXIS2_FAULT_IN_FLOW (3) — ошибка на входящем потоке
     *   AXIS2_FAULT_OUT_FLOW (4)— ошибка на исходящем потоке
     */
    int flow = axis2_msg_ctx_get_flow(msg_ctx, env);

    const char *flow_name = "UNKNOWN";
    switch (flow) {
        case AXIS2_IN_FLOW:        flow_name = "IN";        break;
        case AXIS2_OUT_FLOW:       flow_name = "OUT";       break;
        case AXIS2_FAULT_IN_FLOW:  flow_name = "FAULT_IN";  break;
        case AXIS2_FAULT_OUT_FLOW: flow_name = "FAULT_OUT"; break;
        default:                   flow_name = "???";       break;
    }

    /*
     * Получаем информацию о сервисе и операции.
     * На момент вызова обработчика на фазе Transport эти значения
     * могут быть ещё не установлены (диспетчеризация происходит позже),
     * поэтому проверяем на NULL.
     */
    axis2_svc_t *svc = axis2_msg_ctx_get_svc(msg_ctx, env);
    axis2_op_t  *op  = axis2_msg_ctx_get_op(msg_ctx, env);

    const char *svc_name = "unknown";
    const char *op_name  = "unknown";

    if (svc) {
        const axutil_qname_t *qname = axis2_svc_get_qname(svc, env);
        if (qname) {
            svc_name = axutil_qname_get_localpart(qname, env);
        }
    }

    if (op) {
        const axutil_qname_t *qname = axis2_op_get_qname(op, env);
        if (qname) {
            op_name = axutil_qname_get_localpart(qname, env);
        }
    }

    /* Выводим информацию о сообщении */
    printf("[LogHandler] Flow=%s | Service=%s | Operation=%s\n",
           flow_name, svc_name, op_name);

    /* ВСЕГДА возвращаем AXIS2_SUCCESS, чтобы не прерывать цепочку */
    return AXIS2_SUCCESS;
}

/*
 * log_handler_create() — ФАБРИКА обработчика.
 *
 * Вызывается ядром Axis2/C через handler_create_func_map модуля.
 * Создаёт новый экземпляр обработчика для использования в цепочке фаз.
 *
 * Параметры:
 *   env          — окружение Axis2
 *   handler_name — имя обработчика (axutil_string_t)
 *
 * Возвращает:
 *   axis2_handler_t* — готовый к использованию обработчик.
 *
 * ВАЖНО: каждый вызов создаёт НОВЫЙ экземпляр. Ядро может создавать
 * несколько экземпляров для разных потоков (thread-local).
 */
static axis2_handler_t *AXIS2_CALL
log_handler_create(const axutil_env_t *env, axutil_string_t *handler_name)
{
    (void)handler_name;

    /*
     * Используем стандартную фабрику axis2_handler_create() для создания
     * обработчика. Она выделяет память и инициализирует внутренние поля.
     */
    axis2_handler_t *handler = axis2_handler_create(env);
    if (!handler) return NULL;

    /*
     * Привязываем функцию invoke через axis2_handler_set_invoke().
     * Это КОРРЕКТНЫЙ способ настройки обработчика в Axis2/C 2.0.0.
     *
     * Ручная установка handler->ops->invoke НЕВЕРНА — структура axis2_handler_t
     * в версии 2.0.0 НЕ использует паттерн ops.
     */
    axis2_handler_set_invoke(handler, env, log_handler_invoke);

    return handler;
}

/* =========================================================================
 * МОДУЛЬ LOGGING MODULE
 * ========================================================================= */

/*
 * log_module_init() — инициализация модуля.
 *
 * Вызывается ОДИН РАЗ при загрузке модуля в Axis2/C.
 * Здесь можно:
 *   - Открыть файл лога
 *   - Инициализировать глобальные структуры модуля
 *   - Прочитать конфигурационные параметры из module_desc
 *
 * Параметры:
 *   module      — экземпляр модуля
 *   conf_ctx    — контекст конфигурации ядра
 *   module_desc — дескриптор модуля (параметры из axis2.xml)
 */
static axis2_status_t AXIS2_CALL
log_module_init(
    axis2_module_t      *module,
    const axutil_env_t  *env,
    axis2_conf_ctx_t    *conf_ctx,
    axis2_module_desc_t *module_desc)
{
    (void)module;
    (void)env;
    (void)conf_ctx;
    (void)module_desc;

    printf("[LoggingModule] Initialized\n");

    return AXIS2_SUCCESS;
}

/*
 * log_module_shutdown() — завершение работы модуля.
 *
 * Вызывается при остановке Axis2/C. Здесь освобождаем ресурсы модуля.
 */
static axis2_status_t AXIS2_CALL
log_module_shutdown(
    axis2_module_t     *module,
    const axutil_env_t *env)
{
    (void)module;
    (void)env;
    printf("[LoggingModule] Shutdown\n");
    return AXIS2_SUCCESS;
}

/*
 * log_module_fill_handler_create_func_map() — регистрация фабрик обработчиков.
 *
 * ЭТО КЛЮЧЕВАЯ ФУНКЦИЯ МОДУЛЯ. Она заполняет карту handler_create_func_map —
 * хеш-таблицу, где ключ — имя обработчика, значение — указатель на функцию-фабрику.
 *
 * Когда ядру нужно вставить обработчик в фазу, оно:
 *   1. Читает handler_create_func_map модуля
 *   2. Находит фабрику по имени обработчика
 *   3. Вызывает фабрику для создания экземпляра обработчика
 *   4. Вставляет обработчик в фазу согласно phaseRule
 *
 * Имена обработчиков используются в axis2.xml в элементах <handler>.
 */
static axis2_status_t AXIS2_CALL
log_module_fill_handler_create_func_map(
    axis2_module_t    *module,
    const axutil_env_t *env)
{
    axutil_hash_t *map = module->handler_create_func_map;

    /* Создаём строку с именем обработчика — она будет ключом в карте */
    axutil_string_t *handler_name = axutil_string_create(env, "LogHandler");

    /*
     * Регистрируем фабрику в карте:
     *   ключ   — axutil_string_t "LogHandler"
     *   значение — указатель на функцию log_handler_create
     *
     * AXIS2_HASH_KEY_STRING означает, что ключ сравнивается как C-строка.
     */
    axutil_hash_set(map, handler_name, AXIS2_HASH_KEY_STRING,
                    (void *)log_handler_create);

    printf("[LoggingModule] Registered handler: LogHandler\n");

    return AXIS2_SUCCESS;
}

/*
 * axis2_mod_logging_create() — ЭКСПОРТИРУЕМАЯ точка входа модуля.
 *
 * Axis2/C вызывает эту функцию для создания экземпляра модуля.
 * Имя функции формируется по соглашению: axis2_mod_<имя_модуля>_create.
 *
 * В axis2.xml модуль регистрируется как:
 *   <module ref="logging" class="axis2_mod_logging"/>
 *
 * Функция:
 *   1. Выделяет память под axis2_module_t
 *   2. Заполняет таблицу ops (init, shutdown, fill_handler_create_func_map)
 *   3. Создаёт пустую карту handler_create_func_map
 *   4. Возвращает указатель на модуль
 */
AXIS2_EXPORT axis2_module_t *AXIS2_CALL
axis2_mod_logging_create(const axutil_env_t *env)
{
    axutil_allocator_t *allocator = env->allocator;

    /* Выделяем память под структуру модуля */
    axis2_module_t *module = (axis2_module_t *)
        AXIS2_MALLOC(allocator, sizeof(axis2_module_t));
    if (!module) return NULL;
    memset(module, 0, sizeof(axis2_module_t));

    /*
     * Выделяем НЕКОНСТАНТНУЮ структуру ops и заполняем её.
     *
     * В struct axis2_module поле ops объявлено как
     *   const axis2_module_ops_t *ops;
     * Это означает, что доступ ЧЕРЕЗ модуль даёт const-ссылку,
     * но мы можем создать неконстантную структуру и присвоить адрес.
     */
    axis2_module_ops_t *ops_fill = (axis2_module_ops_t *)
        AXIS2_MALLOC(allocator, sizeof(axis2_module_ops_t));
    if (!ops_fill) {
        AXIS2_FREE(allocator, module);
        return NULL;
    }
    memset(ops_fill, 0, sizeof(axis2_module_ops_t));

    /* Привязываем реализации к интерфейсу модуля */
    ops_fill->init                          = log_module_init;
    ops_fill->shutdown                      = log_module_shutdown;
    ops_fill->fill_handler_create_func_map  = log_module_fill_handler_create_func_map;

    /* Присваиваем указатель (const автоматически добавляется через lvalue) */
    module->ops = ops_fill;

    /* Создаём карту фабрик обработчиков */
    module->handler_create_func_map = axutil_hash_make((axutil_env_t *)env);
    if (!module->handler_create_func_map) {
        AXIS2_FREE(allocator, ops_fill);
        AXIS2_FREE(allocator, module);
        return NULL;
    }

    printf("[LoggingModule] Module created\n");

    return module;
}

#ifdef __cplusplus
}
#endif
