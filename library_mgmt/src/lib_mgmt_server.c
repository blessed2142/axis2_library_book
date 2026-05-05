/*
 * lib_mgmt_server.c — Сервер SOAP-сервиса управления библиотекой
 *
 * Исправленная версия:
 *   1. Не дублирует вызов axis2_build_conf_ctx_with_file
 *   2. Использует fprintf(stderr, ...) для гарантированного вывода
 *   3. Корректно добавляет сервис в конфигурацию HTTP-сервера
 */

#include "lib_mgmt.h"
#include <axis2_conf_init.h>
#include <axis2_conf.h>
#include <axis2_conf_ctx.h>
#include <axis2_svc.h>
#include <axis2_op.h>
#include <axis2_module.h>
#include <axis2_module_desc.h>
#include <axis2_phase_resolver.h>
#include <axis2_raw_xml_in_out_msg_recv.h>
#include <axis2_http_server.h>
#include <axis2_transport_receiver.h>
#include <axutil_env.h>
#include <axutil_allocator.h>
#include <axutil_qname.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>

/* Forward-декларации функций из скомпилированных модулей */
axis2_svc_skeleton_t *axis2_get_instance(const axutil_env_t *env);
axis2_module_t *axis2_mod_logging_create(const axutil_env_t *env);
axis2_status_t AXIS2_CALL
axis2_svc_set_target_ns(axis2_svc_t *svc, const axutil_env_t *env,
                        const axis2_char_t *ns);

#define LOG(fmt, ...) fprintf(stderr, "[Server] " fmt "\n", ##__VA_ARGS__)

static axis2_transport_receiver_t *g_server = NULL;
static axutil_env_t               *g_env    = NULL;

static void sig_handler(int sig) {
    (void)sig;
    if (g_server && g_env) {
        fprintf(stderr, "[Server] Shutting down (signal %d)...\n", sig);
        axis2_transport_receiver_stop(g_server, g_env);
    }
}

int main(int argc, char *argv[])
{
    const char *axis2_xml = "../config/axis2.xml";
//     const char *axis2_xml = "../library_mgmt/config/axis2.xml";
    if (argc > 1) axis2_xml = argv[1];

    /* ---- Шаг 1: Создаём окружение Axis2 ---- */
    axutil_env_t *env = axutil_env_create_all("/tmp/server.log", AXIS2_LOG_LEVEL_INFO);
    if (!env) { LOG("FATAL: Failed to create Axis2 environment"); return 1; }
    LOG("Axis2/C environment created");

    /* ---- Шаг 2: Создаём HTTP-сервер из axis2.xml ---- */
    /*
     * axis2_http_server_create_with_file() читает axis2.xml, строит conf_ctx,
     * создаёт транспортные приёмники/отправители, запускает деплоймент-движок.
     *
     * ВАЖНО: используем один вызов вместо дублирования
     * axis2_build_conf_ctx_with_file() + axis2_http_server_create_with_file().
     *
     * Параметры:
     *   env       — окружение Axis2/C
     *   axis2_xml — путь к axis2.xml (относительно build/)
     *   9090      — порт HTTP-сервера
     *
     * Возвращает: axis2_transport_receiver_t* (HTTP-приёмник)
     */
    axis2_transport_receiver_t *http_server =
        axis2_http_server_create_with_file(env, axis2_xml, 9090);
    g_server = http_server;
    g_env    = env;
    if (!http_server) {
        LOG("FATAL: Failed to create HTTP server from %s", axis2_xml);
        axutil_env_free(env);
        return 1;
    }
    LOG("HTTP server object created");

    /*
     * Получаем conf_ctx из HTTP-сервера.
     * ВСЕ дальнейшие манипуляции с конфигурацией должны идти через ЭТОТ conf_ctx.
     */
    axis2_conf_ctx_t *conf_ctx =
        axis2_transport_receiver_get_conf_ctx(http_server, env);
    if (!conf_ctx) { LOG("FATAL: no conf_ctx"); return 1; }

    axis2_conf_t *conf = axis2_conf_ctx_get_conf(conf_ctx, env);
    if (!conf) { LOG("FATAL: no conf"); return 1; }
    LOG("Got configuration context");

    /* ---- Шаг 3: Создаём скелетон сервиса ---- */
    axis2_svc_skeleton_t *skeleton = axis2_get_instance(env);
    if (!skeleton) { LOG("FATAL: Failed to create skeleton"); return 1; }
    LOG("Service skeleton created");

    /* ---- Шаг 4: Создаём сервис LibraryService ---- */
    axutil_qname_t *svc_qname = axutil_qname_create(env,
        "LibraryService", LIB_MGMT_NS, NULL);
    axis2_svc_t *svc = axis2_svc_create_with_qname(env, svc_qname);
    if (!svc) { LOG("FATAL: Failed to create service"); return 1; }

    axis2_svc_set_name(svc, env, "LibraryService");
    axis2_svc_set_target_ns(svc, env, LIB_MGMT_NS);
    axis2_svc_set_impl_class(svc, env, (void *)skeleton);
    LOG("Service '%s' descriptor created", "LibraryService");

    /* ---- Шаг 5: Создаём операции ---- */
    const char *op_names[] = {
        "addBook", "getBookByISBN", "searchBooksByAuthor",
        "borrowBook", "returnBook", "getBorrowedBooks", NULL
    };

    for (int i = 0; op_names[i]; i++) {
        axutil_qname_t *op_qname = axutil_qname_create(env,
            op_names[i], LIB_MGMT_NS, NULL);

        axis2_op_t *op = axis2_op_create_with_qname(env, op_qname);
        if (!op) { LOG("WARNING: Failed to create op '%s'", op_names[i]); continue; }

        /* Все операции — синхронный in-out */
        axis2_op_set_msg_exchange_pattern(op, env, AXIS2_MEP_URI_IN_OUT);

        /* Приёмник raw XML in-out */
        axis2_msg_recv_t *msg_recv = axis2_raw_xml_in_out_msg_recv_create(env);
        if (!msg_recv) { LOG("WARNING: msg_recv fail for '%s'", op_names[i]); continue; }

        axis2_op_set_msg_recv(op, env, msg_recv);
        axis2_svc_add_op(svc, env, op);
        LOG("  Operation '%s' registered", op_names[i]);
    }

    /* ---- Шаг 6: Добавляем сервис в конфигурацию ---- */
    axis2_conf_add_svc(conf, env, svc);
    LOG("Service added to configuration");

    /* ---- Шаг 7: Модуль логирования ---- */
    axis2_module_t *log_module = axis2_mod_logging_create(env);
    axis2_module_desc_t *mod_desc = NULL;

    if (log_module) {
        axis2_module_fill_handler_create_func_map(log_module, env);

        axutil_qname_t *mod_qname = axutil_qname_create(env,
            "logging", NULL, NULL);
        mod_desc = axis2_module_desc_create_with_qname(env, mod_qname);
        if (mod_desc) {
            axis2_module_desc_set_module(mod_desc, env, log_module);
            axis2_conf_add_module(conf, env, mod_desc);

            axis2_phase_resolver_t *resolver =
                axis2_phase_resolver_create_with_config_and_svc(env, conf, svc);
            if (resolver) {
                axis2_phase_resolver_engage_module_to_svc(resolver, env, svc, mod_desc);
                axis2_phase_resolver_build_execution_chains_for_svc(resolver, env);
                axis2_phase_resolver_free(resolver, env);
            }
            LOG("Logging module engaged");
        }
    }

    /* ---- Шаг 8: Запускаем HTTP-сервер ---- */
    LOG("Starting HTTP server on http://localhost:9090/axis2/services/LibraryService");
    LOG("Operations: addBook getBookByISBN searchBooksByAuthor borrowBook returnBook getBorrowedBooks");
    LOG("Press Ctrl+C to stop");

    signal(SIGINT, sig_handler);
    signal(SIGTERM, sig_handler);

    /*
     * axis2_transport_receiver_start() — БЛОКИРУЮЩИЙ вызов.
     * Сервер слушает порт 9090 и обрабатывает запросы в этом потоке.
     */
    axis2_status_t rc = axis2_transport_receiver_start(http_server, env);
    LOG("Server stopped (rc=%d)", rc);

    /* ---- Очистка ---- */
    axis2_transport_receiver_free(http_server, env);
    axutil_env_free(env);
    LOG("Cleanup complete");

    return 0;
}
