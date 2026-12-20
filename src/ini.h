#ifndef INI_H
#define INI_H

#include <stddef.h>

/*
 * Load key=value settings from path.
 * required=0: a missing file is success and leaves outputs unchanged.
 * required=1: a missing file is an error.
 * Only keys present in the file overwrite the matching outputs.
 * Returns 0 on success, -1 on error.
 */
int ini_load(const char *path, int required,
             int *port, char *data, size_t data_sz,
             char *db, size_t db_sz, int *wsl);

/*
 * Second config pass after modules are loaded.
 * Applies <module>.<key> entries. Returns 0 on success, -1 on error.
 */
int ini_apply_modules(const char *path);

#endif
