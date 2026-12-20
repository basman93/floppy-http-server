#ifndef FLOPPY_H
#define FLOPPY_H

/* Shared limits for the floppy HTTP server. */

#define FLOPPY_PORT        8080
#define FLOPPY_NAME_MAX    7
#define FLOPPY_BLOB_MAX    (400 * 1024)
#define FLOPPY_STATIC_MAX  (512 * 1024)
#define FLOPPY_COPIES      3
#define FLOPPY_PATH_MAX    512
#define FLOPPY_FILE_MAX    (FLOPPY_PATH_MAX + 16)
#define FLOPPY_REAL_MAX    1024
#define FLOPPY_HEADER_MAX  8192
#define FLOPPY_IO_SEC      10
#define FLOPPY_DATA_DIR    "data"
#define FLOPPY_DB_DIR      "db"
#define FLOPPY_CONFIG      "server.conf"
#define FLOPPY_TOKEN_MAX   64
#define FLOPPY_TOKEN_SLOTS 16
#define FLOPPY_MODULE_MAX  8
#define FLOPPY_MODULE_NAME_MAX 15
#define FLOPPY_LISTEN_BACKLOG 8

#endif
