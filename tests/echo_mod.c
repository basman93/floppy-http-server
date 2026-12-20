#include "floppy_module.h"

#include <string.h>

static const floppy_host *host;
static char body[64] = "echo";

static int copy_body(const char *src)
{
    size_t n = strlen(src);

    if (n == 0 || n >= sizeof body) {
        return -1;
    }
    memcpy(body, src, n + 1);
    return 0;
}

static int echo_config(const char *key, const char *value)
{
    if (strcmp(key, "echo.body") == 0) {
        return copy_body(value);
    }
    return -1;
}

static int echo_handle(const floppy_request *req)
{
    int head_only;

    if (req == NULL || req->path == NULL || strcmp(req->path, "/echo") != 0) {
        return FLOPPY_MOD_PASS;
    }
    if (strcmp(req->method, "GET") != 0 && strcmp(req->method, "HEAD") != 0) {
        host->reply(req->fd, 405, "Method Not Allowed", "text/plain; charset=utf-8",
                    (const unsigned char *)"Method Not Allowed\n", 19, 0);
        return FLOPPY_MOD_DONE;
    }
    head_only = strcmp(req->method, "HEAD") == 0;
    host->reply(req->fd, 200, "OK", "text/plain; charset=utf-8",
                (const unsigned char *)body, strlen(body), head_only);
    return FLOPPY_MOD_DONE;
}

static const floppy_module echo_module = {
    FLOPPY_MODULE_ABI,
    "echo",
    echo_config,
    NULL,
    echo_handle,
    NULL,
    NULL,
    NULL,
    NULL,
    NULL
};

FLOPPY_MODULE_EXPORT
const floppy_module *floppy_module_entry(const floppy_host *h)
{
    if (h == NULL || h->abi != FLOPPY_MODULE_ABI) {
        return NULL;
    }
    host = h;
    return &echo_module;
}
