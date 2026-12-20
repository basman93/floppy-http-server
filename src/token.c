#include "token.h"
#include "tmr.h"
#include "sha256.h"
#include "floppy.h"

#include <string.h>
#include <ctype.h>

enum {
    TOKEN_NONE = 0,
    TOKEN_PLAIN = 1,
    TOKEN_SHA256 = 2
};

typedef struct {
    char name[FLOPPY_NAME_MAX + 1];
    int kind[3];
    char value[3][FLOPPY_TOKEN_MAX + 1];
} token_slot;

static token_slot slots[FLOPPY_TOKEN_SLOTS];

static token_slot *find_slot(const char *name, int create)
{
    int i;
    int free_i = -1;

    for (i = 0; i < FLOPPY_TOKEN_SLOTS; i++) {
        if (slots[i].name[0] == '\0') {
            if (free_i < 0) {
                free_i = i;
            }
            continue;
        }
        if (strcmp(slots[i].name, name) == 0) {
            return &slots[i];
        }
    }
    if (!create || free_i < 0) {
        return NULL;
    }
    memset(&slots[free_i], 0, sizeof slots[free_i]);
    memcpy(slots[free_i].name, name, strlen(name) + 1);
    return &slots[free_i];
}

static int hex_ok(const char *s)
{
    size_t i;

    if (strlen(s) != 64) {
        return 0;
    }
    for (i = 0; i < 64; i++) {
        if (!isxdigit((unsigned char)s[i])) {
            return 0;
        }
    }
    return 1;
}

static void hex_lower(char *s)
{
    for (; *s; s++) {
        *s = (char)tolower((unsigned char)*s);
    }
}

static int parse_value(const char *value, int *kind, char *out)
{
    if (value[0] == '\0') {
        *kind = TOKEN_NONE;
        out[0] = '\0';
        return 0;
    }
    if (strncmp(value, "plain:", 6) == 0) {
        size_t n = strlen(value + 6);
        if (n < 1 || n > FLOPPY_TOKEN_MAX) {
            return -1;
        }
        *kind = TOKEN_PLAIN;
        memcpy(out, value + 6, n + 1);
        return 0;
    }
    if (strncmp(value, "sha256:", 7) == 0) {
        if (!hex_ok(value + 7)) {
            return -1;
        }
        *kind = TOKEN_SHA256;
        memcpy(out, value + 7, 65);
        hex_lower(out);
        return 0;
    }
    return -1;
}

static int const_eq(const char *a, const char *b)
{
    size_t i;
    size_t n = strlen(a);
    size_t m = strlen(b);
    unsigned diff = (unsigned)(n ^ m);

    for (i = 0; i < n && i < m; i++) {
        diff |= (unsigned char)a[i] ^ (unsigned char)b[i];
    }
    return diff == 0;
}

static int access_ok(int access)
{
    return access == TOKEN_READ || access == TOKEN_WRITE || access == TOKEN_DELETE;
}

int token_set(const char *name, int access, const char *value)
{
    token_slot *slot;
    int kind;
    char parsed[FLOPPY_TOKEN_MAX + 1];

    if (!tmr_name_ok(name) || !access_ok(access) || value == NULL) {
        return -1;
    }
    if (parse_value(value, &kind, parsed) != 0) {
        return -1;
    }
    slot = find_slot(name, kind != TOKEN_NONE);
    if (slot == NULL) {
        return kind == TOKEN_NONE ? 0 : -1;
    }
    slot->kind[access] = kind;
    memcpy(slot->value[access], parsed, strlen(parsed) + 1);
    if (slot->kind[TOKEN_READ] == TOKEN_NONE &&
        slot->kind[TOKEN_WRITE] == TOKEN_NONE &&
        slot->kind[TOKEN_DELETE] == TOKEN_NONE) {
        slot->name[0] = '\0';
    }
    return 0;
}

int token_required(const char *name, int access)
{
    token_slot *slot = find_slot(name, 0);

    if (slot == NULL || !access_ok(access)) {
        return 0;
    }
    return slot->kind[access] != TOKEN_NONE;
}

int token_allows(const char *name, int access, const char *got)
{
    token_slot *slot = find_slot(name, 0);
    int kind;
    const char *need;
    char hex[65];

    if (slot == NULL || !access_ok(access)) {
        return 1;
    }
    kind = slot->kind[access];
    need = slot->value[access];
    if (kind == TOKEN_NONE) {
        return 1;
    }
    if (got == NULL) {
        return 0;
    }
    if (kind == TOKEN_PLAIN) {
        return const_eq(need, got);
    }
    sha256_hex((const unsigned char *)got, strlen(got), hex);
    return const_eq(need, hex);
}
