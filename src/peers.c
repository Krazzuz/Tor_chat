#include "peers.h"
#include "sessions.h"
#include "utils.h"
#include "queue.h"
#include "network_threads.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <libwebsockets.h>

Peer peers[MAX_PEERS];
int peer_count = 0;
pthread_mutex_t peers_mutex = PTHREAD_MUTEX_INITIALIZER;

int find_peer_index(const char *onion){
   for (int i = 0; i < peer_count; i++){
        if (strcmp(peers[i].onion, onion) == 0)
            return i;
    }
    return -1;
}

int contact_field_is_valid(const char *value)
{
    return value[0] != '\0' &&
           strchr(value, '\t') == NULL &&
           strchr(value, '\r') == NULL &&
           strchr(value, '\n') == NULL;
}

int save_peers(void)
{
    char tmp_path[sizeof(CONTACTS_FILE) + 5];
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", CONTACTS_FILE);

    FILE *f = fopen(tmp_path, "w");
    if (!f) {
        perror("fopen contacts temp file");
        return -1;
    }

    for (int i = 0; i < peer_count; i++) {
        if (fprintf(f, "%s\t%s\t%s\n",
                    peers[i].name,
                    peers[i].onion,
                    peers[i].peer_pk_hex) < 0) {
            perror("write contacts");
            fclose(f);
            unlink(tmp_path);
            return -1;
        }
    }

    if (fclose(f) != 0) {
        perror("close contacts");
        unlink(tmp_path);
        return -1;
    }

    if (rename(tmp_path, CONTACTS_FILE) != 0) {
        perror("rename contacts");
        unlink(tmp_path);
        return -1;
    }

    return 0;
}

void load_peers(void){
    FILE *f = fopen(CONTACTS_FILE, "r");

    if (!f) {
        if(access(CONTACTS_FILE, R_OK) == 0)
            perror("open contacts");

        return;
    }

    peer_count = 0;

    char line[NAME_LEN + ONION_LEN + SP_PUBKEY_LEN * 2 + 16];

    while (peer_count < MAX_PEERS &&
           fgets(line, sizeof(line), f)) {

        line[strcspn(line, "\r\n")] = '\0';

        char *tab1 = strchr(line, '\t');
        if (!tab1)
            continue;

        *tab1 = '\0';
        const char *name = line;
        char *onion_start = tab1 + 1;

        char *tab2 = strchr(onion_start, '\t');
        const char *onion;
        const char *pk_hex = "";

        if (tab2) {
            *tab2 = '\0';
            onion = onion_start;
            pk_hex = tab2 + 1;
        } else {
            onion = onion_start;
        }

        size_t name_len = strlen(name);
        size_t onion_len = strlen(onion);

        if (!contact_field_is_valid(name) ||
            !contact_field_is_valid(onion) ||
            name_len >= NAME_LEN ||
            onion_len >= ONION_LEN ||
            find_peer_index(onion) >= 0) {
            continue;
        }

        memcpy(
            peers[peer_count].name,
            name,
            name_len + 1
        );

        memcpy(
            peers[peer_count].onion,
            onion,
            onion_len + 1
        );

        size_t pk_len = strlen(pk_hex);
        if (pk_len > 0 && pk_len < sizeof(peers[peer_count].peer_pk_hex)) {
            memcpy(peers[peer_count].peer_pk_hex, pk_hex, pk_len + 1);
        } else {
            peers[peer_count].peer_pk_hex[0] = '\0';
        }

        if (pk_len > 0) {
            SecureSession *sess = get_or_create_session(onion);
            if (sess) {
                if (hex_to_bytes(pk_hex, sess->peer_pk, SP_PUBKEY_LEN) == SP_PUBKEY_LEN) {
                    // Do not derive session key from long-term keys
                    // This enforces forward secrecy (must do an ephemeral handshake)
                }
            }
        }

        peer_count++;
    }

    fclose(f);

    lwsl_user(
        "Loaded %d saved contact(s) from %s\n",
        peer_count,
        CONTACTS_FILE
    );
}

void peer_display_safe(const char *onion, char *out, size_t out_len)
{
    pthread_mutex_lock(&peers_mutex);
    int index = find_peer_index(onion);
    if (index >= 0) {
        snprintf(out, out_len, "%s", peers[index].name);
    } else {
        snprintf(out, out_len, "%s", onion);
    }
    pthread_mutex_unlock(&peers_mutex);
}

void update_peer_online_status(const char *onion, int online) {
    int was_offline = 0;
    pthread_mutex_lock(&peers_mutex);
    int idx = find_peer_index(onion);
    if (idx >= 0) {
        if (!peers[idx].is_online && online) {
            was_offline = 1;
        }
        peers[idx].is_online = online;
    }
    pthread_mutex_unlock(&peers_mutex);
    
    char out[ONION_LEN + 32];
    snprintf(out, sizeof(out), "ONLINE_STATUS:%s:%d", onion, online);
    queue_push(out);
    
    if (was_offline) {
        process_send_queue(onion);
    }
    
    if (lws_ctx) {
        lws_cancel_service(lws_ctx);
    }
}
