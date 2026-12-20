#ifndef MODULE_H
#define MODULE_H

#include "floppy_module.h"

/* Internal loader API. Modules include include/floppy_module.h instead. */

/* Drop queued and loaded modules. Used before a fresh config load. */
void module_reset(void);

/* Queue module.<name>=path from config. Returns 0 on success, -1 on error. */
int module_queue(const char *name, const char *path);

int module_queued(void);

/* Fill host pointers after CLI overrides. data_dir and db_dir must stay alive. */
void module_set_host(int port, const char *data_dir, const char *db_dir);

/* Load queued libraries and check the ABI. */
int module_load_all(void);

/* Offer a deferred config key to the matching module. 0 claimed, -1 error. */
int module_config(const char *key, const char *value);

int module_init_all(void);

/* After accept: run I/O module handshake. 0 ok, -1 fail. */
int module_on_accept(int fd);

/* Try HTTP handlers in load order. Same return values as floppy_module.handle. */
int module_handle(const floppy_request *req);

int floppy_io_recv(int fd, char *buf, int n);
int floppy_io_send_all(int fd, const char *buf, size_t n);
void floppy_io_close(int fd);

void module_shutdown(void);

#endif
