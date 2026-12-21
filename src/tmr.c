#include "tmr.h"
#include "floppy.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>

#ifdef _WIN32
#include <io.h>
#include <fcntl.h>
#include <stdint.h>
#include <windows.h>
#ifndef ELOOP
#define ELOOP 114
#endif
#else
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#endif

static char db_dir[FLOPPY_PATH_MAX] = FLOPPY_DB_DIR;

typedef struct {
    char name[FLOPPY_NAME_MAX + 1];
    int copies;
} copy_slot;

static copy_slot copy_slots[FLOPPY_TOKEN_SLOTS];

static int name_char_ok(char c)
{
    return (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') ||
           c == '_' || c == '-';
}

int tmr_name_ok(const char *name)
{
    size_t n;
    size_t i;

    if (name == NULL) {
        return 0;
    }
    n = strlen(name);
    if (n < 1 || n > FLOPPY_NAME_MAX) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        if (!name_char_ok(name[i])) {
            return 0;
        }
    }
    return 1;
}

static int dir_copy_ok(const char *dir)
{
    size_t n;

    if (dir == NULL || dir[0] == '\0') {
        return 0;
    }
    n = strlen(dir);
    /* Leave room for '/', name, copy digit, ".dat" and the terminator. */
    if (n + 1 + FLOPPY_NAME_MAX + 1 + 4 >= FLOPPY_FILE_MAX) {
        return 0;
    }
    return 1;
}

int tmr_set_db_dir(const char *dir)
{
    size_t n;

    if (!dir_copy_ok(dir)) {
        return -1;
    }
    n = strlen(dir);
    while (n > 1 && (dir[n - 1] == '/' || dir[n - 1] == '\\')) {
        n--;
    }
    if (n >= sizeof db_dir) {
        return -1;
    }
    memcpy(db_dir, dir, n);
    db_dir[n] = '\0';
    return 0;
}

int tmr_copies(const char *name)
{
    int i;

    if (name == NULL) {
        return FLOPPY_COPIES;
    }
    for (i = 0; i < FLOPPY_TOKEN_SLOTS; i++) {
        if (copy_slots[i].name[0] != '\0' && strcmp(copy_slots[i].name, name) == 0) {
            return copy_slots[i].copies;
        }
    }
    return FLOPPY_COPIES;
}

int tmr_set_copies(const char *name, int copies)
{
    int i;
    int free_i = -1;

    if (!tmr_name_ok(name) || (copies != 1 && copies != FLOPPY_COPIES)) {
        return -1;
    }
    for (i = 0; i < FLOPPY_TOKEN_SLOTS; i++) {
        if (copy_slots[i].name[0] == '\0') {
            if (free_i < 0) {
                free_i = i;
            }
            continue;
        }
        if (strcmp(copy_slots[i].name, name) == 0) {
            if (copies == FLOPPY_COPIES) {
                copy_slots[i].name[0] = '\0';
                copy_slots[i].copies = 0;
            } else {
                copy_slots[i].copies = copies;
            }
            return 0;
        }
    }
    if (copies == FLOPPY_COPIES) {
        return 0;
    }
    if (free_i < 0) {
        return -1;
    }
    memcpy(copy_slots[free_i].name, name, strlen(name) + 1);
    copy_slots[free_i].copies = copies;
    return 0;
}

static void copy_path(char *dst, size_t dstsz, const char *name, int copy, const char *ext)
{
    /* copy is 1..3; ext is ".dat" or ".tmp" */
    snprintf(dst, dstsz, "%s/%s%d%s", db_dir, name, copy, ext);
}

static int is_link(const char *path)
{
#ifdef _WIN32
    DWORD attr = GetFileAttributesA(path);
    return attr != INVALID_FILE_ATTRIBUTES &&
           (attr & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
    struct stat st;
    return lstat(path, &st) == 0 && S_ISLNK(st.st_mode);
#endif
}

static int fd_is_reg(int fd)
{
#ifdef _WIN32
    struct _stat st;
    return _fstat(fd, &st) == 0 && (st.st_mode & _S_IFREG) != 0;
#else
    struct stat st;
    return fstat(fd, &st) == 0 && S_ISREG(st.st_mode);
#endif
}

static FILE *open_nofollow(const char *path, int write)
{
#ifdef _WIN32
    HANDLE h;
    int fd;
    DWORD access = write ? GENERIC_WRITE : GENERIC_READ;
    DWORD disp = write ? CREATE_ALWAYS : OPEN_EXISTING;
    DWORD flags = FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT;

    h = CreateFileA(path, access, FILE_SHARE_READ, NULL, disp, flags, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        return NULL;
    }
    {
        BY_HANDLE_FILE_INFORMATION info;
        if (!GetFileInformationByHandle(h, &info) ||
            (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
            CloseHandle(h);
            errno = ELOOP;
            return NULL;
        }
    }
    fd = _open_osfhandle((intptr_t)h, write ? _O_WRONLY : _O_RDONLY);
    if (fd < 0) {
        CloseHandle(h);
        return NULL;
    }
    if (!fd_is_reg(fd)) {
        _close(fd);
        errno = ELOOP;
        return NULL;
    }
    {
        FILE *f = _fdopen(fd, write ? "wb" : "rb");
        if (f == NULL) {
            _close(fd);
            return NULL;
        }
        return f;
    }
#else
    int flags = write ? (O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW)
                      : (O_RDONLY | O_NOFOLLOW);
    int fd = open(path, flags, 0600);
    FILE *f;

    if (fd < 0) {
        return NULL;
    }
    if (!fd_is_reg(fd)) {
        close(fd);
        errno = ELOOP;
        return NULL;
    }
    f = fdopen(fd, write ? "wb" : "rb");
    if (f == NULL) {
        close(fd);
        return NULL;
    }
    return f;
#endif
}

static int file_size(const char *path, long *out, int *exists)
{
#ifdef _WIN32
    struct _stat st;
    if (is_link(path)) {
        *exists = 1;
        *out = -1;
        return 0;
    }
    if (_stat(path, &st) != 0) {
        if (errno == ENOENT) {
            *exists = 0;
            *out = 0;
            return 0;
        }
        return -1;
    }
#else
    struct stat st;
    if (lstat(path, &st) != 0) {
        if (errno == ENOENT) {
            *exists = 0;
            *out = 0;
            return 0;
        }
        return -1;
    }
    if (S_ISLNK(st.st_mode) || !S_ISREG(st.st_mode)) {
        *exists = 1;
        *out = -1;
        return 0;
    }
#endif
    if (st.st_size < 0 || st.st_size > (long)FLOPPY_BLOB_MAX) {
        /* Treat an oversized or negative length as a damaged copy. */
        *exists = 1;
        *out = -1;
        return 0;
    }
    *exists = 1;
    *out = (long)st.st_size;
    return 0;
}

static long consensus_length(const long *sz, const int *present, int copies)
{
    int i;
    int n = 0;
    long vals[FLOPPY_COPIES];
    int j;
    int k;

    for (i = 0; i < copies; i++) {
        if (present[i] && sz[i] >= 0) {
            vals[n++] = sz[i];
        }
    }
    if (n == 0) {
        return -1;
    }
    if (n == 1) {
        return vals[0];
    }
    /* Majority length, else the median of the observed lengths. */
    for (j = 0; j < n; j++) {
        int votes = 0;
        for (k = 0; k < n; k++) {
            if (vals[k] == vals[j]) {
                votes++;
            }
        }
        if (votes >= 2) {
            return vals[j];
        }
    }
    /* Insertion sort, then median. */
    for (j = 1; j < n; j++) {
        long v = vals[j];
        k = j;
        while (k > 0 && vals[k - 1] > v) {
            vals[k] = vals[k - 1];
            k--;
        }
        vals[k] = v;
    }
    return vals[n / 2];
}

static int sync_file(FILE *f)
{
    if (fflush(f) != 0) {
        return -1;
    }
#ifdef _WIN32
    if (FlushFileBuffers((HANDLE)_get_osfhandle(_fileno(f))) == 0) {
        return -1;
    }
#else
    if (fsync(fileno(f)) != 0) {
        return -1;
    }
#endif
    return 0;
}

static int replace_file(const char *tmp, const char *dst)
{
#ifdef _WIN32
    if (!MoveFileExA(tmp, dst, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return -1;
    }
    return 0;
#else
    if (rename(tmp, dst) != 0) {
        return -1;
    }
    return 0;
#endif
}

static int write_tmp_copy(const char *name, int copy, const unsigned char *data, size_t len)
{
    char tmp[FLOPPY_FILE_MAX];
    FILE *f;
    size_t wrote;

    copy_path(tmp, sizeof tmp, name, copy, ".tmp");
    if (is_link(tmp)) {
        remove(tmp);
    }

    f = open_nofollow(tmp, 1);
    if (f == NULL) {
        return -1;
    }
#ifndef _WIN32
    if (fchmod(fileno(f), 0600) != 0) {
        fclose(f);
        remove(tmp);
        return -1;
    }
#endif
    wrote = 0;
    if (len > 0) {
        wrote = fwrite(data, 1, len, f);
    }
    if (wrote != len || sync_file(f) != 0) {
        fclose(f);
        remove(tmp);
        return -1;
    }
    if (fclose(f) != 0) {
        remove(tmp);
        return -1;
    }
    return 0;
}

static int commit_tmp_copy(const char *name, int copy)
{
    char tmp[FLOPPY_FILE_MAX];
    char dst[FLOPPY_FILE_MAX];

    copy_path(tmp, sizeof tmp, name, copy, ".tmp");
    copy_path(dst, sizeof dst, name, copy, ".dat");
    if (replace_file(tmp, dst) != 0) {
        remove(tmp);
        return -1;
    }
#ifndef _WIN32
    chmod(dst, 0600);
#endif
    return 0;
}

static void drop_tmp_copies(const char *name)
{
    int i;

    for (i = 0; i < FLOPPY_COPIES; i++) {
        char tmp[FLOPPY_FILE_MAX];
        copy_path(tmp, sizeof tmp, name, i + 1, ".tmp");
        remove(tmp);
    }
}

static void drop_extra_copies(const char *name, int copies)
{
    int i;

    for (i = copies; i < FLOPPY_COPIES; i++) {
        char path[FLOPPY_FILE_MAX];
        copy_path(path, sizeof path, name, i + 1, ".dat");
        remove(path);
    }
}

static int write_copy_atomic(const char *name, int copy, const unsigned char *data, size_t len)
{
    if (write_tmp_copy(name, copy, data, len) != 0) {
        return -1;
    }
    return commit_tmp_copy(name, copy);
}

static int read_copy(const char *name, int copy, unsigned char **out, long *out_len, int *present)
{
    char path[FLOPPY_FILE_MAX];
    FILE *f;
    long sz;
    unsigned char *buf;
    size_t nread;

    copy_path(path, sizeof path, name, copy, ".dat");
    *out = NULL;
    *out_len = 0;
    *present = 0;

    if (is_link(path)) {
        *present = 1;
        *out_len = -1;
        return 0;
    }

    f = open_nofollow(path, 0);
    if (f == NULL) {
        if (errno == ENOENT) {
            return 0;
        }
        if (errno == ELOOP) {
            *present = 1;
            *out_len = -1;
            return 0;
        }
        return -1;
    }
    if (fseek(f, 0, SEEK_END) != 0) {
        fclose(f);
        return -1;
    }
    sz = ftell(f);
    if (sz < 0) {
        fclose(f);
        return -1;
    }
    if (sz > (long)FLOPPY_BLOB_MAX) {
        /* Damaged copy: longer than the allowed blob. Ignore its bytes. */
        fclose(f);
        *present = 1;
        *out_len = -1;
        return 0;
    }
    if (fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return -1;
    }
    buf = NULL;
    if (sz > 0) {
        buf = (unsigned char *)malloc((size_t)sz);
        if (buf == NULL) {
            fclose(f);
            return -1;
        }
        nread = fread(buf, 1, (size_t)sz, f);
        if (nread != (size_t)sz) {
            free(buf);
            fclose(f);
            return -1;
        }
    }
    fclose(f);
    *out = buf;
    *out_len = sz;
    *present = 1;
    return 0;
}

static int copies_exist(const char *name, int copies, int *present, long *sz)
{
    int i;
    int any = 0;

    for (i = 0; i < FLOPPY_COPIES; i++) {
        present[i] = 0;
        sz[i] = 0;
    }
    for (i = 0; i < copies; i++) {
        char path[FLOPPY_FILE_MAX];
        copy_path(path, sizeof path, name, i + 1, ".dat");
        if (file_size(path, &sz[i], &present[i]) != 0) {
            return -1;
        }
        if (present[i]) {
            any = 1;
        }
    }
    return any ? 0 : 1;
}

int tmr_head(const char *name, long *out_len)
{
    int present[FLOPPY_COPIES];
    long sz[FLOPPY_COPIES];
    int rc;
    long len;
    int copies;

    if (!tmr_name_ok(name)) {
        return -1;
    }
    copies = tmr_copies(name);
    rc = copies_exist(name, copies, present, sz);
    if (rc != 0) {
        return rc;
    }
    len = consensus_length(sz, present, copies);
    if (len < 0) {
        /* All present copies have an unusable length. */
        len = 0;
    }
    if (out_len) {
        *out_len = len;
    }
    return 0;
}

int tmr_is_new(const char *name, int *is_new)
{
    int present[FLOPPY_COPIES];
    long sz[FLOPPY_COPIES];
    int rc;

    rc = copies_exist(name, tmr_copies(name), present, sz);
    if (rc < 0) {
        return -1;
    }
    *is_new = (rc == 1);
    return 0;
}

static unsigned char vote_byte(const unsigned char *const *buf,
                               const long *len,
                               const int *present,
                               int copies,
                               long pos)
{
    int bit;
    unsigned char out = 0;

    for (bit = 0; bit < 8; bit++) {
        int ones = 0;
        int zeros = 0;
        int i;
        unsigned char mask = (unsigned char)(1u << bit);

        for (i = 0; i < copies; i++) {
            if (!present[i] || len[i] < 0 || pos >= len[i] || buf[i] == NULL) {
                continue;
            }
            if (buf[i][pos] & mask) {
                ones++;
            } else {
                zeros++;
            }
        }
        if (ones > zeros) {
            out = (unsigned char)(out | mask);
        } else if (ones == zeros && ones > 0) {
            /* Tie (two copies disagree, third absent): keep the lowest copy. */
            for (i = 0; i < copies; i++) {
                if (present[i] && len[i] >= 0 && pos < len[i] && buf[i] != NULL) {
                    if (buf[i][pos] & mask) {
                        out = (unsigned char)(out | mask);
                    }
                    break;
                }
            }
        }
    }
    return out;
}

static int copy_matches(const unsigned char *buf, long len, int present,
                        const unsigned char *data, size_t dlen)
{
    if (!present || len < 0) {
        return 0;
    }
    if ((size_t)len != dlen) {
        return 0;
    }
    if (dlen == 0) {
        return 1;
    }
    return memcmp(buf, data, dlen) == 0;
}

int tmr_read(const char *name, unsigned char **out, size_t *out_len)
{
    unsigned char *buf[FLOPPY_COPIES];
    long len[FLOPPY_COPIES];
    int present[FLOPPY_COPIES];
    int i;
    int any = 0;
    long clen;
    unsigned char *data;
    int need_heal = 0;
    int copies;

    if (!tmr_name_ok(name) || out == NULL || out_len == NULL) {
        return -1;
    }

    copies = tmr_copies(name);
    for (i = 0; i < FLOPPY_COPIES; i++) {
        buf[i] = NULL;
        len[i] = 0;
        present[i] = 0;
    }
    for (i = 0; i < copies; i++) {
        if (read_copy(name, i + 1, &buf[i], &len[i], &present[i]) != 0) {
            int j;
            for (j = 0; j < i; j++) {
                free(buf[j]);
            }
            return -1;
        }
        if (present[i]) {
            any = 1;
        }
    }
    if (!any) {
        return 1;
    }

    clen = consensus_length(len, present, copies);
    if (clen < 0) {
        clen = 0;
    }
    if (clen > (long)FLOPPY_BLOB_MAX) {
        clen = FLOPPY_BLOB_MAX;
    }

    data = NULL;
    if (clen > 0) {
        data = (unsigned char *)malloc((size_t)clen);
        if (data == NULL) {
            for (i = 0; i < FLOPPY_COPIES; i++) {
                free(buf[i]);
            }
            return -1;
        }
        for (i = 0; i < clen; i++) {
            data[i] = vote_byte((const unsigned char *const *)buf, len, present,
                                copies, i);
        }
    }

    for (i = 0; i < copies; i++) {
        if (!copy_matches(buf[i], len[i], present[i], data, (size_t)clen)) {
            need_heal = 1;
            break;
        }
    }

    if (need_heal) {
        for (i = 0; i < copies; i++) {
            if (!copy_matches(buf[i], len[i], present[i], data, (size_t)clen)) {
                if (write_copy_atomic(name, i + 1, data, (size_t)clen) != 0) {
                    /* Still return the repaired bytes; healing can retry later. */
                    break;
                }
            }
        }
    }

    for (i = 0; i < FLOPPY_COPIES; i++) {
        free(buf[i]);
    }
    *out = data;
    *out_len = (size_t)clen;
    return 0;
}

int tmr_write(const char *name, const unsigned char *data, size_t len)
{
    int i;
    int copies;

    if (!tmr_name_ok(name) || len > FLOPPY_BLOB_MAX) {
        return -1;
    }
    if (len > 0 && data == NULL) {
        return -1;
    }
    copies = tmr_copies(name);
    /* Write every temp copy before replacing any live file. */
    for (i = 0; i < copies; i++) {
        if (write_tmp_copy(name, i + 1, data, len) != 0) {
            drop_tmp_copies(name);
            return -1;
        }
    }
    for (i = 0; i < copies; i++) {
        if (commit_tmp_copy(name, i + 1) != 0) {
            drop_tmp_copies(name);
            return -1;
        }
    }
    drop_extra_copies(name, copies);
    drop_tmp_copies(name);
    return 0;
}

int tmr_delete(const char *name)
{
    int i;
    int any = 0;
    int failed = 0;

    if (!tmr_name_ok(name)) {
        return -1;
    }
    for (i = 0; i < FLOPPY_COPIES; i++) {
        char path[FLOPPY_FILE_MAX];
        char tmp[FLOPPY_FILE_MAX];
        int present = 0;
        long sz = 0;

        copy_path(path, sizeof path, name, i + 1, ".dat");
        copy_path(tmp, sizeof tmp, name, i + 1, ".tmp");
        remove(tmp);
        if (file_size(path, &sz, &present) != 0) {
            return -1;
        }
        if (!present) {
            continue;
        }
        any = 1;
        if (remove(path) != 0 && errno != ENOENT) {
            failed = 1;
        }
    }
    if (!any) {
        return 1;
    }
    return failed ? -1 : 0;
}
