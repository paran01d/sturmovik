/* A small CivetWeb server for tests/civetweb/run.sh: serves argv[1] as files (the code of
 * CVE-2025-55763, which the game leaves out) and parses forms at /form (CVE-2025-9648).
 * Prints its port; stops when its standard input ends. */
#include <stdio.h>
#include <string.h>

#include "civetweb.h"

static int found(const char *key, const char *filename, char *path, size_t n, void *u)
{
    (void)key, (void)filename, (void)path, (void)n, (void)u;
    return MG_FORM_FIELD_STORAGE_GET;
}
static int get(const char *key, const char *value, size_t n, void *u)
{
    (void)key, (void)u;
    volatile char c = 0;
    for (size_t i = 0; i < n; i++) c ^= value[i]; /* (an out-of-bounds length shows) */
    return MG_FORM_FIELD_HANDLE_GET;
}
static int form(struct mg_connection *c, void *u)
{
    (void)u;
    struct mg_form_data_handler h = {found, get, NULL, NULL};
    int n = mg_handle_form_request(c, &h);
    mg_printf(c, "HTTP/1.1 200 OK\r\nContent-Length: 0\r\nX-Fields: %d\r\nConnection: close\r\n\r\n", n);
    return 200;
}

int main(int argc, char **argv)
{
    (void)argc;
    const char *o[] = {"listening_ports", "127.0.0.1:0", "document_root", argv[1], "num_threads", "4", "request_timeout_ms", "3000", NULL};
    struct mg_callbacks cb;
    memset(&cb, 0, sizeof cb);
    mg_init_library(0);
    struct mg_context *x = mg_start(&cb, NULL, o);
    struct mg_server_port p;
    if (!x || mg_get_server_ports(x, 1, &p) != 1) return 2;
    mg_set_request_handler(x, "/form", form, NULL);
    printf("%d\n", p.port);
    fflush(stdout);
    while (getchar() != EOF) {}
    mg_stop(x);
    mg_exit_library();
    return 0;
}
