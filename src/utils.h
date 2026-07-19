#ifndef UTILS_H
#define UTILS_H

#include <stddef.h>
#include <stdint.h>

void bytes_to_hex(const uint8_t *src, size_t len, char *dst);
int hex_to_bytes(const char *src, uint8_t *dst, size_t max_len);

void append_to_log(const char *onion, const char *line);
void append_to_queue(const char *onion, const char *msg);
void remove_failed_from_log(const char *onion, const char *text);

void load_our_onion(void);

#endif
