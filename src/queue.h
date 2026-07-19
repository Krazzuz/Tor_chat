#ifndef QUEUE_H
#define QUEUE_H

#include <stddef.h>

void queue_push(const char *msg);
int queue_pop(char *out_msg, size_t max_len);

#endif
