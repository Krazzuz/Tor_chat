#include "queue.h"
#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

typedef struct MsgNode {
    char data[MAX_PAYLOAD];
    struct MsgNode *next;
} MsgNode;

static MsgNode *queue_head = NULL;
static MsgNode *queue_tail = NULL;
static pthread_mutex_t queue_mutex = PTHREAD_MUTEX_INITIALIZER;

void queue_push(const char *msg) {
    MsgNode *node = malloc(sizeof(MsgNode));
    if (!node) return;
    snprintf(node->data, sizeof(node->data), "%s", msg);
    node->next = NULL;

    pthread_mutex_lock(&queue_mutex);
    if (!queue_head) {
        queue_head = node;
        queue_tail = node;
    } else {
        queue_tail->next = node;
        queue_tail = node;
    }
    pthread_mutex_unlock(&queue_mutex);
}

int queue_pop(char *out_msg, size_t max_len) {
    pthread_mutex_lock(&queue_mutex);
    if (!queue_head) {
        pthread_mutex_unlock(&queue_mutex);
        return 0;
    }
    MsgNode *temp = queue_head;
    snprintf(out_msg, max_len, "%s", temp->data);
    queue_head = queue_head->next;
    if (!queue_head) {
        queue_tail = NULL;
    }
    free(temp);
    pthread_mutex_unlock(&queue_mutex);
    return 1;
}
