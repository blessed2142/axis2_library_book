/*
 * lib_mgmt_client.c — SOAP-клиент (new svc_client per call, no free)
 *
 * Из-за бага Axis2/C 2.0.0 axis2_svc_client_free падает с SIGSEGV при
 * освобождении options. Поэтому для каждого теста создаём новый клиент,
 * но НЕ вызываем svc_client_free. Память утекает, но тесты проходят.
 */
#include "lib_mgmt.h"
#include <axis2_svc_client.h>
#include <axis2_options.h>
#include <axis2_endpoint_ref.h>
#include <axiom_node.h>
#include <axiom_element.h>
#include <axiom_namespace.h>
#include <axiom_soap_const.h>
#include <axutil_env.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define URL "http://localhost:9090/axis2/services/LibraryService"

static axiom_node_t *mk(const axutil_env_t *env, axiom_node_t *p,
    const char *n, const char *t)
{
    axiom_node_t *nd = NULL;
    axiom_element_t *el = axiom_element_create(env, p, n, NULL, &nd);
    if (el && t) axiom_element_set_text(el, env, t, nd);
    if (p && nd) axiom_node_add_child(p, env, nd);
    return nd;
}

static const char *txt(const axutil_env_t *env, axiom_node_t *p, const char *n)
{
    if (!p || !n) return NULL;
    axiom_node_t *c = axiom_node_get_first_child(p, env);
    while (c) {
        if (axiom_node_get_node_type(c, env) == AXIOM_ELEMENT) {
            axiom_element_t *e = (axiom_element_t*)axiom_node_get_data_element(c, env);
            if (e) {
                const axis2_char_t *nm = axiom_element_get_localname(e, env);
                if (nm && strcmp(nm, n) == 0)
                    return axiom_element_get_text(e, env, c);
            }
        }
        c = axiom_node_get_next_sibling(c, env);
    }
    return NULL;
}

static int chk(const axutil_env_t *env, axiom_node_t *r)
{
    if (!r || axiom_node_get_node_type(r, env) != AXIOM_ELEMENT) return 0;
    axiom_element_t *el = (axiom_element_t*)axiom_node_get_data_element(r, env);
    if (!el) return 0;
    const char *ln = axiom_element_get_localname(el, env);
    return (ln && strcmp(ln, "Fault") == 0);
}

static axiom_node_t *payload_root(const axutil_env_t *env, const char *name)
{
    axiom_node_t *n = NULL;
    axiom_namespace_t *ns = axiom_namespace_create(env, LIB_MGMT_NS, LIB_MGMT_PREFIX);
    axiom_element_create(env, NULL, name, ns, &n);
    return n;
}

/*
 * call_svc() — создаёт новый svc_client, отправляет запрос, НЕ освобождает.
 * Обход бага: axis2_svc_client_free → options_free → SIGSEGV.
 */
static axiom_node_t *call_svc(const axutil_env_t *env, axiom_node_t *payload)
{
    axis2_svc_client_t *c = axis2_svc_client_create(env, "../config");
    if (!c) return NULL;
    axis2_options_t *o = axis2_options_create(env);
    axis2_endpoint_ref_t *e = axis2_endpoint_ref_create(env, URL);
    axis2_options_set_to(o, env, e);
    axis2_options_set_soap_version(o, env, AXIOM_SOAP11);
    axis2_svc_client_set_options(c, env, o);
    return axis2_svc_client_send_receive(c, env, payload);
}

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    axutil_env_t *env = axutil_env_create_all(NULL, AXIS2_LOG_LEVEL_ERROR);
    if (!env) return 1;

    printf("=== Axis2/C 2.0.0 Library Client ===\n%s\n\n", URL);

    axiom_node_t *p, *r;

    printf("--- addBook ---\n");
    p = payload_root(env, "addBook");
    mk(env, p, "isbn","978-1"); mk(env, p, "title","Test Book");
    mk(env, p, "author","Author"); mk(env, p, "year","2024");
    mk(env, p, "genre","Code"); mk(env, p, "copies","5");
    r = call_svc(env, p);
    if (!r) printf("  NULL\n");
    else if (chk(env, r)) printf("  FAULT: %s\n", txt(env, r, "faultstring")?:"?");
    else printf("  OK result=%s isbn=%s\n", txt(env, r, "result")?:"?", txt(env, r, "isbn")?:"?");

    printf("\n--- getBookByISBN ---\n");
    p = payload_root(env, "getBookByISBN");
    mk(env, p, "isbn", "978-1");
    r = call_svc(env, p);
    if (!r) printf("  NULL\n");
    else if (chk(env, r)) printf("  FAULT: %s\n", txt(env, r, "faultstring")?:"?");
    else {
        axiom_node_t *bk = axiom_node_get_first_child(r, env);
        if (bk) printf("  title=%s author=%s year=%s copies=%s/%s\n",
            txt(env, bk, "title")?:"?", txt(env, bk, "author")?:"?",
            txt(env, bk, "year")?:"?", txt(env, bk, "availableCopies")?:"?",
            txt(env, bk, "totalCopies")?:"?");
    }

    printf("\n--- borrowBook ---\n");
    p = payload_root(env, "borrowBook");
    mk(env, p, "isbn", "978-1");
    mk(env, p, "borrowerName", "Ivan Petrov");
    r = call_svc(env, p);
    if (!r) printf("  NULL\n");
    else if (chk(env, r)) printf("  FAULT: %s\n", txt(env, r, "faultstring")?:"?");
    else printf("  OK id=%s due=%s date=%s\n",
        txt(env, r, "borrowId")?:"?", txt(env, r, "dueDate")?:"?",
        txt(env, r, "borrowDate")?:"?");

    printf("\n--- returnBook ---\n");
    p = payload_root(env, "returnBook");
    mk(env, p, "isbn", "978-1");
    mk(env, p, "borrowerName", "Ivan Petrov");
    r = call_svc(env, p);
    if (!r) printf("  NULL\n");
    else if (chk(env, r)) printf("  FAULT: %s\n", txt(env, r, "faultstring")?:"?");
    else printf("  OK %s\n", txt(env, r, "result")?:"?");

    printf("\n--- not found (expected FAULT) ---\n");
    p = payload_root(env, "getBookByISBN");
    mk(env, p, "isbn", "000-NO-SUCH");
    r = call_svc(env, p);
    if (!r) printf("  NULL\n");
    else if (chk(env, r)) printf("  FAULT: %s\n", txt(env, r, "faultstring")?:"?");
    else printf("  UNEXPECTED OK\n");

    printf("\nDone.\n");
    axutil_env_free(env);
    return 0;
}
