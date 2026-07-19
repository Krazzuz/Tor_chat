#ifndef WS_HANDLERS_H
#define WS_HANDLERS_H

#include <libwebsockets.h>
#include <stddef.h>

extern char ws_send_buf[];
extern size_t ws_send_len;
extern int want_to_send;

extern struct lws_protocols protocols[];

void ws_reply(const char *msg);

#endif
