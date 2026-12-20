#ifndef TOKEN_H
#define TOKEN_H

enum {
    TOKEN_READ = 0,
    TOKEN_WRITE = 1,
    TOKEN_DELETE = 2
};

/*
 * Store a config value for one database token.
 * Empty clears the slot. Otherwise the value must be
 * plain:<token> or sha256:<64 hex chars>.
 */
int token_set(const char *name, int access, const char *value);

/* 1 if a token is required for this name and access, else 0. */
int token_required(const char *name, int access);

/* 1 if access is allowed. Missing required token or mismatch returns 0. */
int token_allows(const char *name, int access, const char *got);

#endif
