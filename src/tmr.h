#ifndef TMR_H
#define TMR_H

#include <stddef.h>

/*
 * Redundant storage for one named blob.
 * Files: <db>/<name>1.dat and, with three copies, <name>2.dat and <name>3.dat.
 * Default is 3 copies. copies must be 1 or 3.
 *
 * Returns: 0 on success, 1 if the resource does not exist, -1 on I/O error.
 */

int tmr_name_ok(const char *name);

/* Directory that holds the copies. Returns 0 on success, -1 if unusable. */
int tmr_set_db_dir(const char *dir);

/* Set copy count for one database. copies=3 restores the default. */
int tmr_set_copies(const char *name, int copies);

/* Configured copy count for name, or 3 if unset. */
int tmr_copies(const char *name);

/* Existence and consensus length via stat only (no content read). */
int tmr_head(const char *name, long *out_len);

/* Read, majority-vote, and rewrite any copy that disagrees. */
int tmr_read(const char *name, unsigned char **out, size_t *out_len);

/* 1 if none of the configured copies exist yet, else 0. -1 on I/O error. */
int tmr_is_new(const char *name, int *is_new);

/* Atomically write the same bytes to the configured copies. */
int tmr_write(const char *name, const unsigned char *data, size_t len);

int tmr_delete(const char *name);

#endif
