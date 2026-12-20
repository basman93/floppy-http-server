#include "module.h"
#include "floppy.h"
#include "http.h"

#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <winsock2.h>
#include <windows.h>
#else
#include <unistd.h>
#include <dlfcn.h>
#include <sys/socket.h>
#endif

typedef const floppy_module *(*module_entry_fn)(const floppy_host *host);

typedef struct {
    char name[FLOPPY_MODULE_NAME_MAX + 1];
    char path[FLOPPY_PATH_MAX];
    void *handle;
    const floppy_module *mod;
} module_slot;

static module_slot slots[FLOPPY_MODULE_MAX];
static int slot_count;
static int io_index = -1;
static floppy_host host;
static char host_data[FLOPPY_PATH_MAX];
static char host_db[FLOPPY_PATH_MAX];

static int name_char_ok(char c)
{
    return (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') ||
           c == '_' || c == '-';
}

static int module_name_ok(const char *name)
{
    size_t n;
    size_t i;

    if (name == NULL) {
        return 0;
    }
    n = strlen(name);
    if (n < 1 || n > FLOPPY_MODULE_NAME_MAX) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        if (!name_char_ok(name[i])) {
            return 0;
        }
    }
    return 1;
}

static int raw_recv(int fd, char *buf, int n)
{
#ifdef _WIN32
    return recv(fd, buf, n, 0);
#else
    return (int)recv(fd, buf, (size_t)n, 0);
#endif
}

static int raw_send(int fd, const char *buf, int n)
{
#ifdef _WIN32
    return send(fd, buf, n, 0);
#else
    return (int)send(fd, buf, (size_t)n, 0);
#endif
}

static void raw_close(int fd)
{
#ifdef _WIN32
    closesocket(fd);
#else
    close(fd);
#endif
}

static int copy_path(char *dst, size_t dstsz, const char *src)
{
    size_t n = strlen(src);

    if (n == 0 || n >= dstsz) {
        return -1;
    }
    memcpy(dst, src, n + 1);
    return 0;
}

/* Bare names such as lua.mod are loaded from the current directory. */
static int load_path(char *dst, size_t dstsz, const char *src)
{
    if (strchr(src, '/') != NULL || strchr(src, '\\') != NULL) {
        return copy_path(dst, dstsz, src);
    }
    if (strlen(src) + 2 >= dstsz) {
        return -1;
    }
    dst[0] = '.';
    dst[1] = '/';
    memcpy(dst + 2, src, strlen(src) + 1);
    return 0;
}

static void host_log(const char *msg)
{
    if (msg != NULL) {
        fputs(msg, stderr);
        if (msg[0] != '\0' && msg[strlen(msg) - 1] != '\n') {
            fputc('\n', stderr);
        }
    }
}

static void host_reply(int fd, int code, const char *reason, const char *ctype,
                       const unsigned char *body, size_t body_len, int head_only)
{
    http_reply(fd, code, reason, ctype, body, body_len, head_only);
}

static void unload_slot(module_slot *slot)
{
    if (slot->mod != NULL && slot->mod->shutdown != NULL) {
        slot->mod->shutdown();
    }
    if (slot->handle != NULL) {
#ifdef _WIN32
        FreeLibrary((HMODULE)slot->handle);
#else
        dlclose(slot->handle);
#endif
    }
    slot->handle = NULL;
    slot->mod = NULL;
}

int module_queue(const char *name, const char *path)
{
    int i;

    if (!module_name_ok(name) || path == NULL) {
        return -1;
    }
    for (i = 0; i < slot_count; i++) {
        if (strcmp(slots[i].name, name) == 0) {
            return -1;
        }
    }
    if (slot_count >= FLOPPY_MODULE_MAX) {
        return -1;
    }
    memset(&slots[slot_count], 0, sizeof slots[slot_count]);
    memcpy(slots[slot_count].name, name, strlen(name) + 1);
    if (load_path(slots[slot_count].path, sizeof slots[slot_count].path, path) != 0) {
        return -1;
    }
    slot_count++;
    return 0;
}

int module_queued(void)
{
    return slot_count;
}

void module_set_host(int port, const char *data_dir, const char *db_dir)
{
    memset(&host, 0, sizeof host);
    host.abi = FLOPPY_MODULE_ABI;
    host.port = port;
    if (data_dir != NULL) {
        copy_path(host_data, sizeof host_data, data_dir);
    }
    if (db_dir != NULL) {
        copy_path(host_db, sizeof host_db, db_dir);
    }
    host.data_dir = host_data;
    host.db_dir = host_db;
    host.io_recv = floppy_io_recv;
    host.io_send_all = floppy_io_send_all;
    host.io_close = floppy_io_close;
    host.reply = host_reply;
    host.log = host_log;
}

int module_load_all(void)
{
    int i;

    if (host.abi != FLOPPY_MODULE_ABI) {
        module_set_host(FLOPPY_PORT, FLOPPY_DATA_DIR, FLOPPY_DB_DIR);
    }

    for (i = 0; i < slot_count; i++) {
        module_entry_fn entry;
        const floppy_module *mod;

#ifdef _WIN32
        slots[i].handle = (void *)LoadLibraryA(slots[i].path);
        if (slots[i].handle == NULL) {
            fprintf(stderr, "Cannot load module %s from %s\n",
                    slots[i].name, slots[i].path);
            module_shutdown();
            return -1;
        }
        entry = (module_entry_fn)GetProcAddress((HMODULE)slots[i].handle,
                                                "floppy_module_entry");
#else
        slots[i].handle = dlopen(slots[i].path, RTLD_NOW | RTLD_LOCAL);
        if (slots[i].handle == NULL) {
            fprintf(stderr, "Cannot load module %s from %s: %s\n",
                    slots[i].name, slots[i].path, dlerror());
            module_shutdown();
            return -1;
        }
        entry = (module_entry_fn)dlsym(slots[i].handle, "floppy_module_entry");
#endif
        if (entry == NULL) {
            fprintf(stderr, "Module %s has no floppy_module_entry\n", slots[i].name);
            module_shutdown();
            return -1;
        }
        mod = entry(&host);
        if (mod == NULL || mod->abi != FLOPPY_MODULE_ABI ||
            mod->name == NULL || strcmp(mod->name, slots[i].name) != 0) {
            fprintf(stderr, "Module %s has an incompatible ABI\n", slots[i].name);
            module_shutdown();
            return -1;
        }
        if ((mod->recv != NULL) != (mod->send != NULL)) {
            fprintf(stderr, "Module %s must provide both recv and send\n",
                    slots[i].name);
            module_shutdown();
            return -1;
        }
        if (mod->recv != NULL) {
            if (io_index >= 0) {
                fprintf(stderr, "Only one I/O module can be loaded\n");
                module_shutdown();
                return -1;
            }
            io_index = i;
        }
        slots[i].mod = mod;
    }
    return 0;
}

int module_config(const char *key, const char *value)
{
    const char *dot;
    size_t nlen;
    int i;

    if (key == NULL || value == NULL) {
        return -1;
    }
    dot = strchr(key, '.');
    if (dot == NULL || dot == key || dot[1] == '\0') {
        fprintf(stderr, "Unknown config key '%s'\n", key);
        return -1;
    }
    nlen = (size_t)(dot - key);
    for (i = 0; i < slot_count; i++) {
        if (strlen(slots[i].name) == nlen &&
            strncmp(slots[i].name, key, nlen) == 0) {
            if (slots[i].mod == NULL || slots[i].mod->config == NULL ||
                slots[i].mod->config(key, value) != 0) {
                fprintf(stderr, "Invalid config value for '%s'\n", key);
                return -1;
            }
            return 0;
        }
    }
    fprintf(stderr, "Unknown config key '%s'\n", key);
    return -1;
}

int module_init_all(void)
{
    int i;

    for (i = 0; i < slot_count; i++) {
        if (slots[i].mod != NULL && slots[i].mod->init != NULL &&
            slots[i].mod->init() != 0) {
            fprintf(stderr, "Module %s failed to start\n", slots[i].name);
            module_shutdown();
            return -1;
        }
    }
    return 0;
}

int module_on_accept(int fd)
{
    int i;

    for (i = 0; i < slot_count; i++) {
        if (slots[i].mod != NULL && slots[i].mod->accept != NULL &&
            slots[i].mod->accept(fd) != 0) {
            return -1;
        }
    }
    return 0;
}

int module_handle(const floppy_request *req)
{
    int i;

    for (i = 0; i < slot_count; i++) {
        int rc;
        if (slots[i].mod == NULL || slots[i].mod->handle == NULL) {
            continue;
        }
        rc = slots[i].mod->handle(req);
        if (rc != FLOPPY_MOD_PASS) {
            return rc;
        }
    }
    return FLOPPY_MOD_PASS;
}

int floppy_io_recv(int fd, char *buf, int n)
{
    if (io_index >= 0 && slots[io_index].mod != NULL &&
        slots[io_index].mod->recv != NULL) {
        return slots[io_index].mod->recv(fd, buf, n);
    }
    return raw_recv(fd, buf, n);
}

int floppy_io_send_all(int fd, const char *buf, size_t n)
{
    size_t sent = 0;

    while (sent < n) {
        int chunk;
        int want = (int)(n - sent);
        if (io_index >= 0 && slots[io_index].mod != NULL &&
            slots[io_index].mod->send != NULL) {
            chunk = slots[io_index].mod->send(fd, buf + sent, want);
        } else {
            chunk = raw_send(fd, buf + sent, want);
        }
        if (chunk <= 0) {
            return -1;
        }
        sent += (size_t)chunk;
    }
    return 0;
}

void floppy_io_close(int fd)
{
    if (io_index >= 0 && slots[io_index].mod != NULL &&
        slots[io_index].mod->close != NULL) {
        slots[io_index].mod->close(fd);
    }
    raw_close(fd);
}

void module_shutdown(void)
{
    int i;

    for (i = slot_count - 1; i >= 0; i--) {
        unload_slot(&slots[i]);
    }
    io_index = -1;
}

void module_reset(void)
{
    module_shutdown();
    memset(slots, 0, sizeof slots);
    slot_count = 0;
    host.abi = 0;
}
