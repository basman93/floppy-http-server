#include "ini.h"
#include "token.h"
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

int ini_load(const char *path, int required,
             int *port, char *data, size_t data_sz,
             char *db, size_t db_sz, int *wsl)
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

        if (strcmp(key, "port") == 0) {
            if (parse_port_val(val, port) != 0) {
                fprintf(stderr, "Invalid port in %s\n", path);
                fclose(f);
                return -1;
            }
        } else if (strcmp(key, "data") == 0) {
            if (copy_val(data, data_sz, val) != 0) {
                fprintf(stderr, "Invalid data path in %s\n", path);
                fclose(f);
                return -1;
            }
        } else if (strcmp(key, "db") == 0) {
            if (copy_val(db, db_sz, val) != 0) {
                fprintf(stderr, "Invalid db path in %s\n", path);
                fclose(f);
                return -1;
            }
        } else if (strcmp(key, "wsl") == 0) {
            if (parse_bool(val, wsl) != 0) {
                fprintf(stderr, "Invalid wsl value in %s\n", path);
                fclose(f);
                return -1;
            }
        } else if (strncmp(key, "db.", 3) == 0) {
            char *dot = strrchr(key + 3, '.');
            int access;
            if (dot == NULL || dot == key + 3) {
                fprintf(stderr, "Invalid db key '%s' in %s\n", key, path);
                fclose(f);
                return -1;
            }
            if (strcmp(dot + 1, "read") == 0) {
                access = TOKEN_READ;
            } else if (strcmp(dot + 1, "write") == 0) {
                access = TOKEN_WRITE;
            } else if (strcmp(dot + 1, "delete") == 0) {
                access = TOKEN_DELETE;
            } else {
                fprintf(stderr, "Invalid db key '%s' in %s\n", key, path);
                fclose(f);
                return -1;
            }
            *dot = '\0';
            if (token_set(key + 3, access, val) != 0) {
                *dot = '.';
                fprintf(stderr, "Invalid token value for '%s' in %s\n", key, path);
                fclose(f);
                return -1;
            }
            *dot = '.';
        } else {
            fprintf(stderr, "Unknown config key '%s' in %s\n", key, path);
            fclose(f);
            return -1;
        }
    }

    fclose(f);
    return 0;
}
