#ifndef HTTP_H
#define HTTP_H

#include <stddef.h>

/* Directory of static assets. Returns 0 on success, -1 if the path is unusable. */
int http_set_data_dir(const char *dir);

/* Listen port, used for Host and Origin checks. */
void http_set_port(int port);

/*
 * Extra allowed Host names, comma-separated. "*" allows any Host.
 * Empty restores localhost-only. Returns 0 on success, -1 if the list is invalid.
 */
int http_set_hosts(const char *list);

/* 1 allows foreign Origin/Referer and sends CORS headers. Default 0. */
void http_set_cross_site(int on);

/* Handle one accepted client socket, then close it. */
void http_handle(int fd);

/* Send a complete HTTP response. Used by the core and by modules. */
void http_reply(int fd, int code, const char *reason, const char *ctype,
                const unsigned char *body, size_t body_len, int head_only);

#endif
