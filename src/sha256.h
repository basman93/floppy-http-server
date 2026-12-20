#ifndef SHA256_H
#define SHA256_H

#include <stddef.h>

/* Write lowercase hex SHA-256 of data into out[65]. */
void sha256_hex(const unsigned char *data, size_t len, char out[65]);

#endif
