#include "ini.h"
#include "token.h"
#include "module.h"
#include "tmr.h"
#include "http.h"
#include "floppy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <errno.h>

static void trim(char *s)
{
    char *p = s;
    char *e;

    while (*p && isspace((unsigned char)*p)) {
        p++;
    }
    if (p != s) {
        memmove(s, p, strlen(p) + 1);
    }
    e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) {
        *--e = '\0';
    }
}

static int copy_val(char *dst, size_t dstsz, const char *src)
{
    size_t n = strlen(src);

    if (n == 0 || n >= dstsz) {
        return -1;
    }
    memcpy(dst, src, n + 1);
    return 0;
}

static int parse_bool(const char *s, int *out)
{
    if (strcmp(s, "1") == 0 || strcmp(s, "true") == 0 || strcmp(s, "yes") == 0) {
        *out = 1;
        return 0;
    }
    if (strcmp(s, "0") == 0 || strcmp(s, "false") == 0 || strcmp(s, "no") == 0) {
        *out = 0;
        return 0;
    }
    return -1;
}

static int parse_port_val(const char *s, int *out)
{
    char *end;
    long v;

    errno = 0;
    v = strtol(s, &end, 10);
    if (errno != 0 || end == s || *end != '\0' || v < 1 || v > 65535) {
        return -1;
    }
    *out = (int)v;
    return 0;
}

static int core_key(const char *key)
{
    return strcmp(key, "port") == 0 ||
           strcmp(key, "data") == 0 ||
           strcmp(key, "db") == 0 ||
           strcmp(key, "wsl") == 0 ||
           strcmp(key, "hosts") == 0 ||
           strcmp(key, "cross_site") == 0 ||
           strncmp(key, "db.", 3) == 0 ||
           strncmp(key, "module.", 7) == 0;
}

static int apply_core_key(const char *path, const char *key, const char *val,
                          int *port, char *data, size_t data_sz,
                          char *db, size_t db_sz, int *wsl)
{
    if (strcmp(key, "port") == 0) {
        if (parse_port_val(val, port) != 0) {
            fprintf(stderr, "Invalid port in %s\n", path);
            return -1;
        }
    } else if (strcmp(key, "data") == 0) {
        if (copy_val(data, data_sz, val) != 0) {
            fprintf(stderr, "Invalid data path in %s\n", path);
            return -1;
        }
    } else if (strcmp(key, "db") == 0) {
        if (copy_val(db, db_sz, val) != 0) {
            fprintf(stderr, "Invalid db path in %s\n", path);
            return -1;
        }
    } else if (strcmp(key, "wsl") == 0) {
        if (parse_bool(val, wsl) != 0) {
            fprintf(stderr, "Invalid wsl value in %s\n", path);
            return -1;
        }
    } else if (strcmp(key, "hosts") == 0) {
        if (http_set_hosts(val) != 0) {
            fprintf(stderr, "Invalid hosts value in %s\n", path);
            return -1;
        }
    } else if (strcmp(key, "cross_site") == 0) {
        int on;
        if (parse_bool(val, &on) != 0) {
            fprintf(stderr, "Invalid cross_site value in %s\n", path);
            return -1;
        }
        http_set_cross_site(on);
    } else if (strncmp(key, "module.", 7) == 0) {
        if (module_queue(key + 7, val) != 0) {
            fprintf(stderr, "Invalid module '%s' in %s\n", key, path);
            return -1;
        }
    } else if (strncmp(key, "db.", 3) == 0) {
        char name[32];
        char *dot = strrchr(key + 3, '.');
        int access;
        size_t nlen;
        if (dot == NULL || dot == key + 3) {
            fprintf(stderr, "Invalid db key '%s' in %s\n", key, path);
            return -1;
        }
        nlen = (size_t)(dot - (key + 3));
        if (nlen >= sizeof name) {
            fprintf(stderr, "Invalid db key '%s' in %s\n", key, path);
            return -1;
        }
        memcpy(name, key + 3, nlen);
        name[nlen] = '\0';
        if (strcmp(dot + 1, "copies") == 0) {
            int copies;
            if (strcmp(val, "1") == 0) {
                copies = 1;
            } else if (strcmp(val, "3") == 0 || val[0] == '\0') {
                copies = FLOPPY_COPIES;
            } else {
                fprintf(stderr, "Invalid copies value for '%s' in %s\n", key, path);
                return -1;
            }
            if (tmr_set_copies(name, copies) != 0) {
                fprintf(stderr, "Invalid copies value for '%s' in %s\n", key, path);
                return -1;
            }
            return 0;
        }
        if (strcmp(dot + 1, "read") == 0) {
            access = TOKEN_READ;
        } else if (strcmp(dot + 1, "write") == 0) {
            access = TOKEN_WRITE;
        } else if (strcmp(dot + 1, "delete") == 0) {
            access = TOKEN_DELETE;
        } else {
            fprintf(stderr, "Invalid db key '%s' in %s\n", key, path);
            return -1;
        }
        if (token_set(name, access, val) != 0) {
            fprintf(stderr, "Invalid token value for '%s' in %s\n", key, path);
            return -1;
        }
    } else {
        return 1;
    }
    return 0;
}

static int read_config(const char *path, int required, int pass,
                       int *port, char *data, size_t data_sz,
                       char *db, size_t db_sz, int *wsl, int *deferred)
{
    FILE *f;
    char line[FLOPPY_PATH_MAX + 32];
    int lineno = 0;

    if (path == NULL || path[0] == '\0') {
        return -1;
    }

    f = fopen(path, "r");
    if (f == NULL) {
        if (!required && errno == ENOENT) {
            return 0;
        }
        fprintf(stderr, "Cannot read config %s\n", path);
        return -1;
    }

    while (fgets(line, sizeof line, f) != NULL) {
        char *eq;
        char *key;
        char *val;
        int rc;

        lineno++;
        if (strchr(line, '\n') == NULL && !feof(f)) {
            fprintf(stderr, "Config line %d too long in %s\n", lineno, path);
            fclose(f);
            return -1;
        }
        trim(line);
        if (line[0] == '\0' || line[0] == '#' || line[0] == ';') {
            continue;
        }
        if (line[0] == '[') {
            fprintf(stderr, "Sections are not supported in %s\n", path);
            fclose(f);
            return -1;
        }
        eq = strchr(line, '=');
        if (eq == NULL) {
            fprintf(stderr, "Invalid config line %d in %s\n", lineno, path);
            fclose(f);
            return -1;
        }
        *eq = '\0';
        key = line;
        val = eq + 1;
        trim(key);
        trim(val);

        if (pass == 0) {
            rc = apply_core_key(path, key, val, port, data, data_sz, db, db_sz, wsl);
            if (rc < 0) {
                fclose(f);
                return -1;
            }
            if (rc > 0) {
                if (deferred != NULL) {
                    *deferred = 1;
                }
            }
        } else if (!core_key(key)) {
            if (module_config(key, val) != 0) {
                fclose(f);
                return -1;
            }
        }
    }

    fclose(f);
    return 0;
}

int ini_load(const char *path, int required,
             int *port, char *data, size_t data_sz,
             char *db, size_t db_sz, int *wsl)
{
    int deferred = 0;

    module_reset();
    if (read_config(path, required, 0, port, data, data_sz, db, db_sz, wsl,
                    &deferred) != 0) {
        return -1;
    }
    if (deferred && module_queued() == 0) {
        /* Re-read so the unknown key is reported with the original message. */
        return read_config(path, required, 1, port, data, data_sz, db, db_sz, wsl,
                           NULL);
    }
    return 0;
}

int ini_apply_modules(const char *path)
{
    int port = 0;
    int wsl = 0;
    char data[2];
    char db[2];

    if (module_queued() == 0) {
        return 0;
    }
    return read_config(path, 1, 1, &port, data, sizeof data, db, sizeof db, &wsl,
                       NULL);
}
