#ifndef CONFIG_H
#define CONFIG_H

#include <libwebsockets.h>

#define MAX_PAYLOAD  4096
#define FILE_PAYLOAD 20000000
#define MAX_PEERS   32
#define MAX_GROUPS  32
#define NAME_LEN    64
#define ONION_LEN   256
#define CONTACTS_FILE "/data/contacts.tsv"
#define GROUPS_DIR "/data/groups"

extern int interrupted;
extern char our_onion[ONION_LEN];
extern struct lws_context *lws_ctx;
extern struct lws *ws_client;
extern int p2p_listen_fd;

#endif
