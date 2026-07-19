#pragma once

#include <stddef.h>
#include <libwebsockets.h>

#define FILE_PAYLOAD 20000000

typedef void(*fs_push_text_fn)(const char *msg);

void file_share_init(struct lws_context *context, fs_push_text_fn push_text);

int file_share_ws_receive(const void *in, size_t len, struct lws *wsi, const char *our_onion, char *reply_out, size_t reply_out_len);

void file_share_handle_p2p(int peer_fd, const char *initial_buf, size_t initial_len, const char *display);

int file_share_queue_pop(char **out, size_t *out_len);
int file_share_queue_has_items(void);

int encrypt_file_payload(const char *recipient, const unsigned char *plain, size_t plain_len, unsigned char *out_cipher);
int decrypt_file_payload(const char *sender, const unsigned char *cipher, size_t cipher_len, unsigned char *out_plain);