#include "http.h"
#include "tmr.h"
#include "token.h"
#include "module.h"
#include "floppy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <io.h>
#define strncasecmp _strnicmp
#define strcasecmp _stricmp
#else
#include <unistd.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#endif

static long long io_deadline_ms;
static char req_extra[FLOPPY_HEADER_MAX];
static int req_extra_len;

static char data_dir[FLOPPY_PATH_MAX] = FLOPPY_DATA_DIR;
static int listen_port = FLOPPY_PORT;
static char extra_hosts[FLOPPY_PATH_MAX];
static int allow_any_host;
static int cross_site;
static char cors_origin[160];

int http_set_data_dir(const char *dir)
{
    size_t n;

    if (dir == NULL || dir[0] == '\0') {
        return -1;
    }
    n = strlen(dir);
    while (n > 1 && (dir[n - 1] == '/' || dir[n - 1] == '\\')) {
        n--;
    }
    if (n >= sizeof data_dir) {
        return -1;
    }
    memcpy(data_dir, dir, n);
    data_dir[n] = '\0';
    return 0;
}

void http_set_port(int port)
{
    if (port >= 1 && port <= 65535) {
        listen_port = port;
    }
}

static int host_token_ok(const char *s, size_t n)
{
    size_t i;

    if (n == 0 || n >= 128) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        unsigned char c = (unsigned char)s[i];
        if (!(isalnum(c) || c == '.' || c == '-' || c == '_' ||
              c == ':' || c == '[' || c == ']')) {
            return 0;
        }
    }
    return 1;
}

int http_set_hosts(const char *list)
{
    const char *p;
    size_t n;

    extra_hosts[0] = '\0';
    allow_any_host = 0;
    if (list == NULL || list[0] == '\0') {
        return 0;
    }
    if (strcmp(list, "*") == 0) {
        allow_any_host = 1;
        return 0;
    }
    n = strlen(list);
    if (n >= sizeof extra_hosts) {
        return -1;
    }
    p = list;
    while (*p) {
        const char *comma = strchr(p, ',');
        size_t tok = comma ? (size_t)(comma - p) : strlen(p);
        if (!host_token_ok(p, tok)) {
            extra_hosts[0] = '\0';
            return -1;
        }
        if (!comma) {
            break;
        }
        p = comma + 1;
    }
    memcpy(extra_hosts, list, n + 1);
    return 0;
}

void http_set_cross_site(int on)
{
    cross_site = on ? 1 : 0;
    if (!cross_site) {
        cors_origin[0] = '\0';
    }
}

static long long now_ms(void)
{
#ifdef _WIN32
    return (long long)GetTickCount64();
#else
    struct timeval tv;

    gettimeofday(&tv, NULL);
    return (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
#endif
}

static void sock_timeouts(int fd)
{
#ifdef _WIN32
    DWORD ms = (DWORD)FLOPPY_IO_SEC * 1000;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (const char *)&ms, sizeof ms);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, (const char *)&ms, sizeof ms);
#else
    struct timeval tv;
    tv.tv_sec = FLOPPY_IO_SEC;
    tv.tv_usec = 0;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof tv);
#endif
}

static int recv_timed(int fd, char *buf, int n)
{
    long long left = io_deadline_ms - now_ms();

    if (left <= 0) {
        return -1;
    }
#ifdef _WIN32
    {
        DWORD ms = (DWORD)left;
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (const char *)&ms, sizeof ms);
    }
#else
    {
        struct timeval tv;
        tv.tv_sec = (time_t)(left / 1000);
        tv.tv_usec = (suseconds_t)((left % 1000) * 1000);
        setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv);
    }
#endif
    return floppy_io_recv(fd, buf, n);
}

static void slash_norm(char *s)
{
    for (; *s; s++) {
        if (*s == '\\') {
            *s = '/';
        }
    }
}

static int resolve_path(const char *in, char *out, size_t outsz)
{
#ifdef _WIN32
    if (_fullpath(out, in, (unsigned int)outsz) == NULL) {
        return -1;
    }
#else
    char *resolved;
    size_t n;

    resolved = realpath(in, NULL);
    if (resolved == NULL) {
        return -1;
    }
    n = strlen(resolved);
    if (n >= outsz) {
        free(resolved);
        return -1;
    }
    memcpy(out, resolved, n + 1);
    free(resolved);
#endif
    slash_norm(out);
    return 0;
}

static int path_is_under(const char *root, const char *resolved)
{
    size_t n;

    if (root == NULL || resolved == NULL || root[0] == '\0') {
        return 0;
    }
    n = strlen(root);
    if (strncmp(resolved, root, n) != 0) {
        return 0;
    }
    return resolved[n] == '\0' || resolved[n] == '/';
}

static int extra_host_ok(const char *name)
{
    const char *p = extra_hosts;

    if (allow_any_host) {
        return 1;
    }
    while (*p) {
        const char *comma = strchr(p, ',');
        size_t n = comma ? (size_t)(comma - p) : strlen(p);
        if (strlen(name) == n && strncasecmp(name, p, n) == 0) {
            return 1;
        }
        if (comma == NULL) {
            break;
        }
        p = comma + 1;
    }
    return 0;
}

static int host_name_ok(const char *name)
{
    return strcasecmp(name, "localhost") == 0 ||
           strcmp(name, "127.0.0.1") == 0 ||
           strcmp(name, "[::1]") == 0 ||
           extra_host_ok(name);
}

/* Accept localhost and configured hosts, with optional :port matching listen_port. */
static int host_ok(const char *host)
{
    char name[128];
    const char *colon;
    size_t n;
    int port = listen_port;

    if (host == NULL || host[0] == '\0') {
        return 0;
    }
    if (host[0] == '[') {
        const char *end = strchr(host, ']');
        if (end == NULL) {
            return 0;
        }
        n = (size_t)(end - host + 1);
        if (n >= sizeof name) {
            return 0;
        }
        memcpy(name, host, n);
        name[n] = '\0';
        if (end[1] == ':') {
            char *ep;
            long v = strtol(end + 2, &ep, 10);
            if (ep == end + 2 || *ep != '\0' || v < 1 || v > 65535) {
                return 0;
            }
            port = (int)v;
        } else if (end[1] != '\0') {
            return 0;
        }
    } else {
        colon = strrchr(host, ':');
        if (colon != NULL) {
            char *ep;
            long v;
            n = (size_t)(colon - host);
            if (n == 0 || n >= sizeof name) {
                return 0;
            }
            memcpy(name, host, n);
            name[n] = '\0';
            v = strtol(colon + 1, &ep, 10);
            if (ep == colon + 1 || *ep != '\0' || v < 1 || v > 65535) {
                return 0;
            }
            port = (int)v;
        } else {
            if (strlen(host) >= sizeof name) {
                return 0;
            }
            strcpy(name, host);
        }
    }
    return host_name_ok(name) && port == listen_port;
}

static int local_http_url_ok(const char *url, int allow_path)
{
    const char *rest;
    char host[128];
    size_t n = 0;

    if (url == NULL || strncmp(url, "http://", 7) != 0) {
        return 0;
    }
    rest = url + 7;
    while (rest[n] && rest[n] != '/' && n + 1 < sizeof host) {
        host[n] = rest[n];
        n++;
    }
    if (n == 0 || (rest[n] != '\0' && rest[n] != '/')) {
        return 0;
    }
    if (!allow_path && rest[n] != '\0') {
        return 0;
    }
    host[n] = '\0';
    return host_ok(host);
}

static int origin_chars_ok(const char *s)
{
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c < 0x20 || c == 0x7f) {
            return 0;
        }
    }
    return 1;
}

static int header_value(const char *headers, const char *name, char *out, size_t outsz);

static void set_cors_from_request(const char *headers)
{
    cors_origin[0] = '\0';
    if (!cross_site) {
        return;
    }
    if (header_value(headers, "Origin", cors_origin, sizeof cors_origin) <= 0 ||
        cors_origin[0] == '\0' || !origin_chars_ok(cors_origin)) {
        memcpy(cors_origin, "*", 2);
    }
}

static void cors_headers(char *out, size_t outsz)
{
    if (!cross_site || cors_origin[0] == '\0') {
        out[0] = '\0';
        return;
    }
    snprintf(out, outsz,
             "Access-Control-Allow-Origin: %s\r\n"
             "Access-Control-Allow-Methods: GET, HEAD, PUT, POST, DELETE, OPTIONS\r\n"
             "Access-Control-Allow-Headers: Authorization, Content-Type\r\n"
             "Vary: Origin\r\n",
             cors_origin);
}

static int hex_val(char c)
{
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

/* Decode %xx in place. Returns 0 on success, -1 on bad encoding or NUL. */
static int url_decode(char *s)
{
    char *r = s;
    char *w = s;

    while (*r) {
        if (*r == '%') {
            int hi;
            int lo;
            int v;
            if (r[1] == '\0' || r[2] == '\0') {
                return -1;
            }
            hi = hex_val(r[1]);
            lo = hex_val(r[2]);
            if (hi < 0 || lo < 0) {
                return -1;
            }
            v = (hi << 4) | lo;
            if (v == 0) {
                return -1;
            }
            *w++ = (char)v;
            r += 3;
        } else {
            *w++ = *r++;
        }
    }
    *w = '\0';
    return 0;
}

static int has_suffix_ci(const char *path, const char *suffix)
{
    size_t lp = strlen(path);
    size_t ls = strlen(suffix);
    size_t i;

    if (lp < ls) {
        return 0;
    }
    for (i = 0; i < ls; i++) {
        if (tolower((unsigned char)path[lp - ls + i]) !=
            tolower((unsigned char)suffix[i])) {
            return 0;
        }
    }
    return 1;
}

static const char *mime_for(const char *path)
{
    if (has_suffix_ci(path, ".html") || has_suffix_ci(path, ".htm")) {
        return "text/html; charset=utf-8";
    }
    if (has_suffix_ci(path, ".css")) {
        return "text/css; charset=utf-8";
    }
    if (has_suffix_ci(path, ".js")) {
        return "application/javascript; charset=utf-8";
    }
    if (has_suffix_ci(path, ".json")) {
        return "application/json";
    }
    if (has_suffix_ci(path, ".svg")) {
        return "image/svg+xml";
    }
    if (has_suffix_ci(path, ".png")) {
        return "image/png";
    }
    if (has_suffix_ci(path, ".jpg") || has_suffix_ci(path, ".jpeg")) {
        return "image/jpeg";
    }
    if (has_suffix_ci(path, ".gif")) {
        return "image/gif";
    }
    if (has_suffix_ci(path, ".ico")) {
        return "image/x-icon";
    }
    if (has_suffix_ci(path, ".wasm")) {
        return "application/wasm";
    }
    if (has_suffix_ci(path, ".txt")) {
        return "text/plain; charset=utf-8";
    }
    if (has_suffix_ci(path, ".woff")) {
        return "font/woff";
    }
    if (has_suffix_ci(path, ".woff2")) {
        return "font/woff2";
    }
    return "application/octet-stream";
}

static int path_blocked_ext(const char *path)
{
    return has_suffix_ci(path, ".dat") ||
           has_suffix_ci(path, ".tmp") ||
           has_suffix_ci(path, ".exe");
}

/* Reject traversal, absolute Windows paths, and control characters. */
static int static_path_ok(const char *path)
{
    const char *p;
    const char *seg;

    if (path[0] != '/') {
        return 0;
    }
    if (strstr(path, "..") != NULL) {
        return 0;
    }
    for (p = path; *p; p++) {
        unsigned char c = (unsigned char)*p;
        if (c < 0x20 || c == 0x7f || c == '\\' || c == ':') {
            return 0;
        }
    }
    /* No empty or dot segments other than the leading slash. */
    seg = path + 1;
    while (*seg) {
        const char *slash = strchr(seg, '/');
        size_t n = slash ? (size_t)(slash - seg) : strlen(seg);
        if (n == 0) {
            return 0;
        }
        if (n == 1 && seg[0] == '.') {
            return 0;
        }
        if (n == 2 && seg[0] == '.' && seg[1] == '.') {
            return 0;
        }
        if (!slash) {
            break;
        }
        seg = slash + 1;
    }
    return 1;
}

static void send_response(int fd, int code, const char *reason,
                          const char *ctype, const char *extra,
                          const unsigned char *body, size_t body_len,
                          int head_only)
{
    char hdr[1536];
    char cors[384];
    int n;

    cors_headers(cors, sizeof cors);
    n = snprintf(hdr, sizeof hdr,
                 "HTTP/1.1 %d %s\r\n"
                 "Content-Type: %s\r\n"
                 "Content-Length: %lu\r\n"
                 "Cache-Control: no-store\r\n"
                 "X-Content-Type-Options: nosniff\r\n"
                 "X-Frame-Options: DENY\r\n"
                 "Referrer-Policy: no-referrer\r\n"
                 "Content-Security-Policy: default-src 'self'; object-src 'none'; base-uri 'none'; frame-ancestors 'none'\r\n"
                 "Connection: close\r\n"
                 "%s"
                 "%s"
                 "\r\n",
                 code, reason,
                 ctype ? ctype : "text/plain; charset=utf-8",
                 (unsigned long)body_len,
                 cors,
                 extra ? extra : "");
    if (n < 0 || (size_t)n >= sizeof hdr) {
        return;
    }
    if (floppy_io_send_all(fd, hdr, (size_t)n) != 0) {
        return;
    }
    if (!head_only && body != NULL && body_len > 0) {
        floppy_io_send_all(fd, (const char *)body, body_len);
    }
}

void http_reply(int fd, int code, const char *reason, const char *ctype,
                const unsigned char *body, size_t body_len, int head_only)
{
    send_response(fd, code, reason, ctype, NULL, body, body_len, head_only);
}

static void send_text(int fd, int code, const char *reason, const char *msg, int head_only)
{
    send_response(fd, code, reason, "text/plain; charset=utf-8", NULL,
                  (const unsigned char *)msg, strlen(msg), head_only);
}

static void send_api(int fd, int code, const char *reason,
                     const char *ctype,
                     const unsigned char *body, size_t body_len,
                     int head_only)
{
    send_response(fd, code, reason, ctype, NULL, body, body_len, head_only);
}

static void send_api_text(int fd, int code, const char *reason, const char *msg)
{
    send_api(fd, code, reason, "text/plain; charset=utf-8",
             (const unsigned char *)msg, strlen(msg), 0);
}

static int find_header_end(const char *buf, int n)
{
    int i;

    for (i = 0; i + 3 < n; i++) {
        if (buf[i] == '\r' && buf[i + 1] == '\n' &&
            buf[i + 2] == '\r' && buf[i + 3] == '\n') {
            return i + 4;
        }
    }
    return -1;
}

/* Read until end of headers. Extra bytes after the blank line stay in req_extra. */
static int read_headers(int fd, char *buf, int cap, int *got)
{
    int n = 0;

    req_extra_len = 0;
    while (n < cap) {
        int want = cap - n;
        int r;
        int end;

        if (want > 1024) {
            want = 1024;
        }
        r = recv_timed(fd, buf + n, want);
        if (r <= 0) {
            return -1;
        }
        n += r;
        end = find_header_end(buf, n);
        if (end > 0) {
            req_extra_len = n - end;
            if (req_extra_len > 0) {
                memcpy(req_extra, buf + end, (size_t)req_extra_len);
            }
            buf[end] = '\0';
            *got = end;
            return 0;
        }
    }
    return -1;
}

static int header_value(const char *headers, const char *name, char *out, size_t outsz)
{
    const char *p = headers;
    size_t nlen = strlen(name);

    /* Skip request line. */
    p = strstr(p, "\r\n");
    if (p == NULL) {
        return 0;
    }
    p += 2;
    while (*p && !(p[0] == '\r' && p[1] == '\n')) {
        const char *eol = strstr(p, "\r\n");
        size_t linelen;
        if (eol == NULL) {
            return 0;
        }
        linelen = (size_t)(eol - p);
        if (linelen > nlen && p[nlen] == ':' &&
            strncasecmp(p, name, nlen) == 0) {
            const char *v = p + nlen + 1;
            size_t vlen;
            while (*v == ' ' || *v == '\t') {
                v++;
            }
            vlen = (size_t)(eol - v);
            if (vlen >= outsz) {
                return -1;
            }
            memcpy(out, v, vlen);
            out[vlen] = '\0';
            return 1;
        }
        p = eol + 2;
    }
    return 0;
}

static int parse_content_length(const char *headers, long *out, int *present)
{
    char val[64];
    char *end;
    long v;

    *present = 0;
    *out = 0;
    {
        int hv = header_value(headers, "Content-Length", val, sizeof val);
        if (hv < 0) {
            return -1;
        }
        if (hv == 0) {
            return 0;
        }
    }
    errno = 0;
    v = strtol(val, &end, 10);
    if (errno != 0 || end == val || *end != '\0' || v < 0) {
        return -1;
    }
    *present = 1;
    *out = v;
    return 0;
}

static int read_body(int fd, unsigned char *buf, long len)
{
    long got = 0;

    if (req_extra_len > 0) {
        int take = req_extra_len;
        if ((long)take > len) {
            take = (int)len;
        }
        memcpy(buf, req_extra, (size_t)take);
        if (take < req_extra_len) {
            memmove(req_extra, req_extra + take, (size_t)(req_extra_len - take));
        }
        req_extra_len -= take;
        got += take;
    }

    while (got < len) {
        int want = (int)(len - got);
        int r;
        if (want > 4096) {
            want = 4096;
        }
        r = recv_timed(fd, (char *)buf + got, want);
        if (r <= 0) {
            return -1;
        }
        got += r;
    }
    return 0;
}

static int open_static(const char *rel, long *sz)
{
    FILE *f;
#ifdef _WIN32
    struct _stat st;
#else
    struct stat st;
#endif

    f = fopen(rel, "rb");
    if (f == NULL) {
        return -1;
    }
#ifdef _WIN32
    if (_stat(rel, &st) != 0 || (st.st_mode & _S_IFREG) == 0) {
        fclose(f);
        return -1;
    }
#else
    if (stat(rel, &st) != 0 || !S_ISREG(st.st_mode)) {
        fclose(f);
        return -1;
    }
#endif
    *sz = (long)st.st_size;
    fclose(f);
    if (*sz < 0 || *sz > (long)FLOPPY_STATIC_MAX) {
        return -1;
    }
    return 0;
}

static int static_resolved_ok(const char *local, char *resolved, size_t resolved_sz)
{
    char root[FLOPPY_REAL_MAX];

    if (resolve_path(data_dir, root, sizeof root) != 0) {
        return 0;
    }
    if (resolve_path(local, resolved, resolved_sz) != 0) {
        return 0;
    }
    return path_is_under(root, resolved);
}

static int path_is_dir(const char *path)
{
#ifdef _WIN32
    struct _stat st;
    return _stat(path, &st) == 0 && (st.st_mode & _S_IFDIR) != 0;
#else
    struct stat st;
    return stat(path, &st) == 0 && S_ISDIR(st.st_mode);
#endif
}

static void serve_static(int fd, const char *url_path, int head_only)
{
    const char *rel;
    char local[FLOPPY_PATH_MAX * 2];
    char resolved[FLOPPY_REAL_MAX];
    long sz = 0;
    FILE *f;
    unsigned char *body = NULL;
    int n;

    if (strcmp(url_path, "/") == 0) {
        rel = "index.html";
    } else {
        if (!static_path_ok(url_path)) {
            send_text(fd, 403, "Forbidden", "Forbidden\n", head_only);
            return;
        }
        rel = url_path + 1;
    }

    if (path_blocked_ext(rel)) {
        send_text(fd, 403, "Forbidden", "Forbidden\n", head_only);
        return;
    }

    n = snprintf(local, sizeof local, "%s/%s", data_dir, rel);
    if (n < 0 || (size_t)n >= sizeof local) {
        send_text(fd, 403, "Forbidden", "Forbidden\n", head_only);
        return;
    }

    if (!static_resolved_ok(local, resolved, sizeof resolved)) {
        send_text(fd, 404, "Not Found", "Not Found\n", head_only);
        return;
    }

    if (path_is_dir(resolved)) {
        char index_path[FLOPPY_REAL_MAX];
        size_t plen = strlen(url_path);
        if (plen > 0 && url_path[plen - 1] != '/') {
            char loc[FLOPPY_PATH_MAX + 32];
            n = snprintf(loc, sizeof loc, "Location: %s/\r\n", url_path);
            if (n > 0 && (size_t)n < sizeof loc) {
                send_response(fd, 302, "Found", "text/plain; charset=utf-8",
                              loc, (const unsigned char *)"Found\n", 6, head_only);
            }
            return;
        }
        n = snprintf(index_path, sizeof index_path, "%s/index.html", resolved);
        if (n < 0 || (size_t)n >= sizeof index_path ||
            !static_resolved_ok(index_path, resolved, sizeof resolved)) {
            send_text(fd, 404, "Not Found", "Not Found\n", head_only);
            return;
        }
    }

    if (open_static(resolved, &sz) != 0) {
        send_text(fd, 404, "Not Found", "Not Found\n", head_only);
        return;
    }

    if (head_only) {
        send_response(fd, 200, "OK", mime_for(resolved), NULL, NULL, (size_t)sz, 1);
        return;
    }

    if (sz > 0) {
        body = (unsigned char *)malloc((size_t)sz);
        if (body == NULL) {
            send_text(fd, 500, "Internal Server Error", "Out of memory\n", 0);
            return;
        }
        f = fopen(resolved, "rb");
        if (f == NULL || fread(body, 1, (size_t)sz, f) != (size_t)sz) {
            if (f) {
                fclose(f);
            }
            free(body);
            send_text(fd, 500, "Internal Server Error", "Read error\n", 0);
            return;
        }
        fclose(f);
    }
    send_response(fd, 200, "OK", mime_for(resolved), NULL, body, (size_t)sz, 0);
    free(body);
}

static int db_name_from_path(const char *path, char *name, size_t namesz)
{
    const char *n;
    size_t len;

    if (strcmp(path, "/db") == 0 || strcmp(path, "/db/") == 0) {
        return -1;
    }
    if (strncmp(path, "/db/", 4) != 0) {
        return -1;
    }
    n = path + 4;
    if (strchr(n, '/') != NULL) {
        return -1;
    }
    len = strlen(n);
    if (len == 0 || len >= namesz) {
        return -1;
    }
    memcpy(name, n, len + 1);
    if (!tmr_name_ok(name)) {
        return -1;
    }
    return 0;
}

static int bearer_token(const char *headers, char *out, size_t outsz)
{
    char auth[FLOPPY_TOKEN_MAX + 16];
    const char *p;
    int hv = header_value(headers, "Authorization", auth, sizeof auth);

    out[0] = '\0';
    if (hv <= 0) {
        return hv;
    }
    if (strncasecmp(auth, "Bearer ", 7) != 0) {
        return -1;
    }
    p = auth + 7;
    while (*p == ' ' || *p == '\t') {
        p++;
    }
    if (*p == '\0' || strlen(p) >= outsz) {
        return -1;
    }
    memcpy(out, p, strlen(p) + 1);
    return 1;
}

static int db_token_ok(int fd, const char *headers, const char *name, int access)
{
    char got[FLOPPY_TOKEN_MAX + 1];
    int hv;

    if (!token_required(name, access)) {
        return 1;
    }
    hv = bearer_token(headers, got, sizeof got);
    if (hv < 0 || !token_allows(name, access, hv > 0 ? got : NULL)) {
        send_api_text(fd, 401, "Unauthorized", "Unauthorized\n");
        return 0;
    }
    return 1;
}

static void handle_db(int fd, const char *method, const char *path,
                      const char *headers, int body_ready,
                      const unsigned char *body, long body_len)
{
    char name[FLOPPY_NAME_MAX + 1];
    int head_only = strcmp(method, "HEAD") == 0;

    if (db_name_from_path(path, name, sizeof name) != 0) {
        send_api_text(fd, 400, "Bad Request", "Invalid database name\n");
        return;
    }

    if (strcmp(method, "GET") == 0 || head_only) {
        if (!db_token_ok(fd, headers, name, TOKEN_READ)) {
            return;
        }
        if (head_only) {
            long len = 0;
            int rc = tmr_head(name, &len);
            if (rc == 1) {
                send_api(fd, 404, "Not Found", "text/plain; charset=utf-8",
                         (const unsigned char *)"Not Found\n", 10, 1);
                return;
            }
            if (rc != 0) {
                send_api_text(fd, 500, "Internal Server Error", "Storage error\n");
                return;
            }
            send_api(fd, 200, "OK", "application/octet-stream", NULL, (size_t)len, 1);
            return;
        } else {
            unsigned char *data = NULL;
            size_t len = 0;
            int rc = tmr_read(name, &data, &len);
            if (rc == 1) {
                send_api_text(fd, 404, "Not Found", "Not Found\n");
                return;
            }
            if (rc != 0) {
                send_api_text(fd, 500, "Internal Server Error", "Storage error\n");
                return;
            }
            send_api(fd, 200, "OK", "application/octet-stream", data, len, 0);
            free(data);
            return;
        }
    }

    if (strcmp(method, "PUT") == 0 || strcmp(method, "POST") == 0) {
        int is_new = 0;
        int rc;
        if (!db_token_ok(fd, headers, name, TOKEN_WRITE)) {
            return;
        }
        if (!body_ready) {
            send_api_text(fd, 411, "Length Required", "Content-Length required\n");
            return;
        }
        if (body_len < 0 || body_len > FLOPPY_BLOB_MAX) {
            send_api_text(fd, 413, "Payload Too Large", "Blob exceeds 400 KB\n");
            return;
        }
        if (tmr_is_new(name, &is_new) != 0) {
            send_api_text(fd, 500, "Internal Server Error", "Storage error\n");
            return;
        }
        rc = tmr_write(name, body, (size_t)body_len);
        if (rc != 0) {
            send_api_text(fd, 500, "Internal Server Error", "Write failed\n");
            return;
        }
        if (is_new) {
            send_api(fd, 201, "Created", "text/plain; charset=utf-8",
                     (const unsigned char *)"Created\n", 8, 0);
        } else {
            send_api(fd, 200, "OK", "text/plain; charset=utf-8",
                     (const unsigned char *)"OK\n", 3, 0);
        }
        return;
    }

    if (strcmp(method, "DELETE") == 0) {
        int rc;
        if (!db_token_ok(fd, headers, name, TOKEN_DELETE)) {
            return;
        }
        rc = tmr_delete(name);
        if (rc == 1) {
            send_api_text(fd, 404, "Not Found", "Not Found\n");
            return;
        }
        if (rc != 0) {
            send_api_text(fd, 500, "Internal Server Error", "Delete failed\n");
            return;
        }
        send_api(fd, 204, "No Content", "text/plain; charset=utf-8", NULL, 0, 0);
        return;
    }

    send_api_text(fd, 405, "Method Not Allowed", "Method Not Allowed\n");
}

void http_handle(int fd)
{
    char *headers;
    int hlen = 0;
    char method[16];
    char path[FLOPPY_PATH_MAX];
    char version[16];
    char reqline[FLOPPY_PATH_MAX + 64];
    char *sp1;
    char *sp2;
    char *line_end;
    char *q;
    const char *query = "";
    size_t reqlen;
    long content_length = 0;
    int have_cl = 0;
    unsigned char *body = NULL;
    int is_db;
    char te[64];

    sock_timeouts(fd);
    io_deadline_ms = now_ms() + (long long)FLOPPY_IO_SEC * 1000;
    cors_origin[0] = '\0';
    req_extra_len = 0;

    headers = (char *)malloc(FLOPPY_HEADER_MAX + 1);
    if (headers == NULL) {
        floppy_io_close(fd);
        return;
    }

    if (read_headers(fd, headers, FLOPPY_HEADER_MAX, &hlen) != 0) {
        free(headers);
        floppy_io_close(fd);
        return;
    }
    set_cors_from_request(headers);

    line_end = strstr(headers, "\r\n");
    if (line_end == NULL) {
        free(headers);
        floppy_io_close(fd);
        return;
    }
    reqlen = (size_t)(line_end - headers);
    if (reqlen == 0 || reqlen >= sizeof reqline) {
        send_text(fd, 414, "URI Too Long", "URI Too Long\n", 0);
        free(headers);
        floppy_io_close(fd);
        return;
    }
    memcpy(reqline, headers, reqlen);
    reqline[reqlen] = '\0';

    sp1 = strchr(reqline, ' ');
    if (sp1 == NULL) {
        send_text(fd, 400, "Bad Request", "Bad Request\n", 0);
        free(headers);
        floppy_io_close(fd);
        return;
    }
    *sp1 = '\0';
    sp2 = strchr(sp1 + 1, ' ');
    if (sp2 == NULL) {
        send_text(fd, 400, "Bad Request", "Bad Request\n", 0);
        free(headers);
        floppy_io_close(fd);
        return;
    }
    *sp2 = '\0';

    if (strlen(reqline) >= sizeof method ||
        strlen(sp2 + 1) >= sizeof version ||
        strlen(sp1 + 1) >= sizeof path) {
        send_text(fd, 414, "URI Too Long", "URI Too Long\n", 0);
        free(headers);
        floppy_io_close(fd);
        return;
    }
    strcpy(method, reqline);
    strcpy(path, sp1 + 1);
    strcpy(version, sp2 + 1);

    if (strncmp(version, "HTTP/1.", 7) != 0) {
        send_text(fd, 505, "HTTP Version Not Supported", "HTTP Version Not Supported\n", 0);
        free(headers);
        floppy_io_close(fd);
        return;
    }

    q = strchr(path, '?');
    if (q) {
        *q = '\0';
        query = q + 1;
    }
    if (url_decode(path) != 0) {
        send_text(fd, 400, "Bad Request", "Bad Request\n", 0);
        free(headers);
        floppy_io_close(fd);
        return;
    }

    {
        char host[128];
        int hv = header_value(headers, "Host", host, sizeof host);
        if (hv <= 0 || !host_ok(host)) {
            send_text(fd, 403, "Forbidden", "Forbidden\n", 0);
            free(headers);
            floppy_io_close(fd);
            return;
        }
    }

    if (!cross_site &&
        (strcmp(method, "PUT") == 0 || strcmp(method, "POST") == 0 ||
         strcmp(method, "DELETE") == 0)) {
        char origin[160];
        char referer[256];
        int ov = header_value(headers, "Origin", origin, sizeof origin);
        int rv = header_value(headers, "Referer", referer, sizeof referer);
        if (ov < 0 || rv < 0 ||
            (ov > 0 && !local_http_url_ok(origin, 0)) ||
            (ov == 0 && rv > 0 && !local_http_url_ok(referer, 1))) {
            send_text(fd, 403, "Forbidden", "Forbidden\n", 0);
            free(headers);
            floppy_io_close(fd);
            return;
        }
    }

    if (header_value(headers, "Transfer-Encoding", te, sizeof te) != 0) {
        send_text(fd, 501, "Not Implemented", "Transfer-Encoding not supported\n", 0);
        free(headers);
        floppy_io_close(fd);
        return;
    }

    if (parse_content_length(headers, &content_length, &have_cl) != 0) {
        send_text(fd, 400, "Bad Request", "Bad Content-Length\n", 0);
        free(headers);
        floppy_io_close(fd);
        return;
    }

    if (strcmp(method, "OPTIONS") == 0) {
        send_response(fd, 204, "No Content", "text/plain; charset=utf-8",
                      NULL, NULL, 0, 1);
        free(headers);
        floppy_io_close(fd);
        return;
    }

    is_db = (strcmp(path, "/db") == 0 || strncmp(path, "/db/", 4) == 0);

    if (have_cl && content_length > 0) {
        if (content_length > FLOPPY_BLOB_MAX) {
            /* Drain is skipped: close after error so a huge upload cannot stall forever.
               Still reject before allocating. */
            if (is_db && (strcmp(method, "PUT") == 0 || strcmp(method, "POST") == 0)) {
                send_api_text(fd, 413, "Payload Too Large", "Blob exceeds 400 KB\n");
            } else {
                send_text(fd, 413, "Payload Too Large", "Payload Too Large\n", 0);
            }
            free(headers);
            floppy_io_close(fd);
            return;
        }
        body = (unsigned char *)malloc((size_t)content_length);
        if (body == NULL) {
            send_text(fd, 500, "Internal Server Error", "Out of memory\n", 0);
            free(headers);
            floppy_io_close(fd);
            return;
        }
        if (read_body(fd, body, content_length) != 0) {
            free(body);
            free(headers);
            floppy_io_close(fd);
            return;
        }
    }

    {
        floppy_request req;
        int mh;

        req.fd = fd;
        req.method = method;
        req.path = path;
        req.query = query;
        req.headers = headers;
        req.body = body;
        req.body_len = have_cl ? content_length : 0;
        req.have_length = have_cl;
        mh = module_handle(&req);
        if (mh < 0) {
            send_text(fd, 500, "Internal Server Error", "Internal Server Error\n", 0);
            free(body);
            free(headers);
            floppy_io_close(fd);
            return;
        }
        if (mh == FLOPPY_MOD_DONE) {
            free(body);
            free(headers);
            floppy_io_close(fd);
            return;
        }
    }

    if (is_db) {
        int body_ready = have_cl || content_length == 0;
        /* A write without Content-Length is rejected. Empty body with CL 0 is fine.
           If the client omitted Content-Length entirely, have_cl is 0. */
        if ((strcmp(method, "PUT") == 0 || strcmp(method, "POST") == 0) && !have_cl) {
            body_ready = 0;
        } else if (strcmp(method, "PUT") == 0 || strcmp(method, "POST") == 0) {
            body_ready = 1;
        }
        handle_db(fd, method, path, headers, body_ready, body, have_cl ? content_length : 0);
    } else if (strcmp(method, "GET") == 0 || strcmp(method, "HEAD") == 0) {
        /* Path traversal and blocked extensions are decided inside serve_static.
           A raw ".." before decode is already rejected by url_decode + check.
           Also reject if the original request contained "..". */
        if (strstr(path, "..") != NULL) {
            send_text(fd, 403, "Forbidden", "Forbidden\n", strcmp(method, "HEAD") == 0);
        } else {
            serve_static(fd, path, strcmp(method, "HEAD") == 0);
        }
    } else {
        send_text(fd, 405, "Method Not Allowed", "Method Not Allowed\n", 0);
    }

    free(body);
    free(headers);
    floppy_io_close(fd);
}
