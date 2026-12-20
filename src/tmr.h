#ifndef TMR_H
#define TMR_H

#include <stddef.h>

/*
 * Triple modular redundancy for one named blob.
 * Files: <db>/<name>1.dat, <db>/<name>2.dat, <db>/<name>3.dat.
 *
 * Returns: 0 on success, 1 if the resource does not exist, -1 on I/O error.
 */

int tmr_name_ok(const char *name);

/* Directory that holds the triple copies. Returns 0 on success, -1 if unusable. */
int tmr_set_db_dir(const char *dir);

/* Existence and consensus length via stat only (no content read). */
int tmr_head(const char *name, long *out_len);

/* Read, majority-vote, and rewrite any copy that disagrees. */
int tmr_read(const char *name, unsigned char **out, size_t *out_len);

/* 1 if none of the three copies exist yet, else 0. -1 on I/O error. */
int tmr_is_new(const char *name, int *is_new);

/* Atomically write the same bytes to all three copies. */
int tmr_write(const char *name, const unsigned char *data, size_t len);

int tmr_delete(const char *name);

#endif
