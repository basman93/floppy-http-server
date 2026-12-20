#ifndef FLOPPY_MODULE_H
#define FLOPPY_MODULE_H

#include <stddef.h>

/*
 * Public ABI for loadable floppy-http-server modules.
 * Include this header only; core internals stay in src/.
 *
 * A module is a shared library that exports:
 *
 *   const floppy_module *floppy_module_entry(const floppy_host *host);
 *
 * Config:
 *   module.<name>=<path>
 *   <name>.<key>=<value>
 */

#define FLOPPY_MODULE_ABI 1

enum {
    FLOPPY_MOD_PASS = 0,
    FLOPPY_MOD_DONE = 1
};

typedef struct {
    int fd;
    const char *method;
    const char *path;
    const char *query;
    const char *headers;
    const unsigned char *body;
    long body_len;
    int have_length;
} floppy_request;

typedef struct {
    int abi;
    int port;
    const char *data_dir;
    const char *db_dir;
    int (*io_recv)(int fd, char *buf, int n);
    int (*io_send_all)(int fd, const char *buf, size_t n);
    void (*io_close)(int fd);
    void (*reply)(int fd, int code, const char *reason, const char *ctype,
                  const unsigned char *body, size_t body_len, int head_only);
    void (*log)(const char *msg);
} floppy_host;

typedef struct {
    int abi;
    const char *name;
    /* 0 = accepted, -1 = invalid value. Unknown keys must return -1. */
    int (*config)(const char *key, const char *value);
    int (*init)(void);
    /* FLOPPY_MOD_DONE if the module sent a response, FLOPPY_MOD_PASS to continue,
       -1 on error. */
    int (*handle)(const floppy_request *req);
    /* Optional I/O hooks. Only one loaded module may provide recv and send. */
    int (*accept)(int fd);
    int (*recv)(int fd, char *buf, int n);
    int (*send)(int fd, const char *buf, int n);
    void (*close)(int fd);
    void (*shutdown)(void);
} floppy_module;

#ifdef _WIN32
#define FLOPPY_MODULE_EXPORT __declspec(dllexport)
#else
#define FLOPPY_MODULE_EXPORT __attribute__((visibility("default")))
#endif

#endif
