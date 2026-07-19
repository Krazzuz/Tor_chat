#ifndef PEERS_H
#define PEERS_H

#include "config.h"
#include "Securityprovider.h"
#include <pthread.h>

typedef struct {
    char name[NAME_LEN];
    char onion[ONION_LEN];
    char peer_pk_hex[SP_PUBKEY_LEN * 2 + 1];
    int is_online;
    int is_sending;
} Peer;

extern Peer peers[MAX_PEERS];
extern int peer_count;
extern pthread_mutex_t peers_mutex;

int find_peer_index(const char *onion);
int contact_field_is_valid(const char *value);
int save_peers(void);
void load_peers(void);
void peer_display_safe(const char *onion, char *out, size_t out_len);
void update_peer_online_status(const char *onion, int online);

#endif
