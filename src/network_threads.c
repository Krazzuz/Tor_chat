#include "network_threads.h"
#include "tor_socks.h"
#include "peers.h"
#include "queue.h"
#include "sessions.h"
#include "utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <libwebsockets.h>
#include "groups.h"

void *distribute_group_key_thread(void *arg) {
    DistributeGroupKeyArgs *args = (DistributeGroupKeyArgs *)arg;
    
    pthread_mutex_lock(&groups_mutex);
    int g_idx = find_group(args->group_id);
    if (g_idx < 0) {
        pthread_mutex_unlock(&groups_mutex);
        free(args);
        return NULL;
    }
    Group *g = &groups[g_idx];
    uint8_t group_key[SP_GROUP_KEY_LEN];
    memcpy(group_key, g->group_key, SP_GROUP_KEY_LEN);
    uint32_t epoch = g->epoch;
    char group_name[NAME_LEN];
    strncpy(group_name, g->name, NAME_LEN);
    pthread_mutex_unlock(&groups_mutex);
    
    char b64_name[NAME_LEN * 2];
    lws_b64_encode_string(group_name, strlen(group_name), b64_name, sizeof(b64_name));
    
    char my_onion[ONION_LEN];
    pthread_mutex_lock(&peers_mutex);
    snprintf(my_onion, sizeof(my_onion), "%s", our_onion);
    pthread_mutex_unlock(&peers_mutex);

    pthread_mutex_lock(&sessions_mutex);
    SecureSession *sess = find_session_locked(args->member_onion);
    if (!sess || !sess->handshake_done) {
        pthread_mutex_unlock(&sessions_mutex);
        printf("distribute_group_key_thread: no secure session with %s\n", args->member_onion);
        free(args);
        return NULL;
    }
    
    uint8_t cipher[SP_NONCE_LEN + SP_MAC_LEN + SP_GROUP_KEY_LEN];
    int enc_len = sp_encrypt(&sess->sec_session, group_key, SP_GROUP_KEY_LEN, cipher);
    pthread_mutex_unlock(&sessions_mutex);
    
    if (enc_len < 0) {
        free(args);
        return NULL;
    }
    
    char *cipher_hex = malloc(enc_len * 2 + 1);
    bytes_to_hex(cipher, enc_len, cipher_hex);
    
    char wire[1024];
    snprintf(wire, sizeof(wire), "GROUP_KEY_ENC:%s:%u:%s:%s:%s",
             args->group_id, epoch, b64_name, my_onion, cipher_hex);
    free(cipher_hex);
    
    int fd = -1;
    int retries = 3;
    while (retries > 0) {
        fd = tor_connect(args->member_onion, 9001);
        if (fd >= 0) break;
        sleep(2);
        retries--;
    }
    
    if (fd >= 0) {
        send(fd, wire, strlen(wire), 0);
        shutdown(fd, SHUT_WR);
        char dummy[16];
        while (recv(fd, dummy, sizeof(dummy), 0) > 0) {}
        close(fd);
        printf("distribute_group_key_thread: sent key for %s to %s\n", args->group_id, args->member_onion);
    } else {
        printf("distribute_group_key_thread: failed to connect to %s\n", args->member_onion);
    }
    
    free(args);
    return NULL;
}

void distribute_group_key_async(const char *group_id, const char *member_onion) {
    DistributeGroupKeyArgs *args = malloc(sizeof(DistributeGroupKeyArgs));
    if (!args) return;
    strncpy(args->group_id, group_id, sizeof(args->group_id)-1);
    args->group_id[sizeof(args->group_id)-1] = '\0';
    strncpy(args->member_onion, member_onion, sizeof(args->member_onion)-1);
    args->member_onion[sizeof(args->member_onion)-1] = '\0';
    
    pthread_t thread;
    if (pthread_create(&thread, NULL, distribute_group_key_thread, args) == 0) {
        pthread_detach(thread);
    } else {
        free(args);
    }
}

typedef struct {
    char group_id[33];
    char sender_onion[ONION_LEN];
    uint32_t epoch;
    char msg_id[17];
    char *cipher_hex;
} RefloodGroupArgs;

void *re_flood_group_msg_thread(void *arg) {
    RefloodGroupArgs *args = (RefloodGroupArgs *)arg;
    
    pthread_mutex_lock(&groups_mutex);
    int g_idx = find_group(args->group_id);
    if (g_idx < 0) {
        pthread_mutex_unlock(&groups_mutex);
        free(args->cipher_hex);
        free(args);
        return NULL;
    }
    Group *g = &groups[g_idx];
    
    char my_onion[ONION_LEN];
    pthread_mutex_lock(&peers_mutex);
    snprintf(my_onion, sizeof(my_onion), "%s", our_onion);
    pthread_mutex_unlock(&peers_mutex);
    
    char wire[MAX_PAYLOAD * 2 + 1024];
    snprintf(wire, sizeof(wire), "GROUP_MSG_ENC:%s:%s:%u:%s:%s",
             args->group_id, args->sender_onion, args->epoch, args->msg_id, args->cipher_hex);
             
    for (int i = 0; i < g->member_count; i++) {
        if (strcmp(g->member_onions[i], my_onion) == 0) continue;
        if (strcmp(g->member_onions[i], args->sender_onion) == 0) continue; // Don't send back to sender
        
        int is_online = 0;
        pthread_mutex_lock(&peers_mutex);
        int p_idx = find_peer_index(g->member_onions[i]);
        if (p_idx >= 0) {
            is_online = peers[p_idx].is_online;
        }
        pthread_mutex_unlock(&peers_mutex);
        
        if (is_online) {
            int fd = tor_connect(g->member_onions[i], 9001);
            if (fd >= 0) {
                send(fd, wire, strlen(wire), 0);
                shutdown(fd, SHUT_WR);
                char dummy[16];
                while (recv(fd, dummy, sizeof(dummy), 0) > 0) {}
                close(fd);
            }
        }
    }
    
    pthread_mutex_unlock(&groups_mutex);
    free(args->cipher_hex);
    free(args);
    return NULL;
}

void re_flood_group_msg_async(const char *group_id, const char *sender_onion, uint32_t epoch, const char *msg_id, const char *cipher_hex) {
    RefloodGroupArgs *args = malloc(sizeof(RefloodGroupArgs));
    if (!args) return;
    strncpy(args->group_id, group_id, sizeof(args->group_id)-1);
    args->group_id[sizeof(args->group_id)-1] = '\0';
    strncpy(args->sender_onion, sender_onion, sizeof(args->sender_onion)-1);
    args->sender_onion[sizeof(args->sender_onion)-1] = '\0';
    args->epoch = epoch;
    strncpy(args->msg_id, msg_id, sizeof(args->msg_id)-1);
    args->msg_id[sizeof(args->msg_id)-1] = '\0';
    args->cipher_hex = strdup(cipher_hex);
    
    pthread_t thread;
    if (pthread_create(&thread, NULL, re_flood_group_msg_thread, args) == 0) {
        pthread_detach(thread);
    } else {
        free(args->cipher_hex);
        free(args);
    }
}

typedef struct {
    char group_id[33];
    char target_onion[ONION_LEN]; 
    int is_kick;
} LeaveKickArgs;

void *leave_kick_thread(void *arg) {
    LeaveKickArgs *args = (LeaveKickArgs *)arg;
    
    pthread_mutex_lock(&groups_mutex);
    int g_idx = find_group(args->group_id);
    if (g_idx < 0) {
        pthread_mutex_unlock(&groups_mutex);
        free(args);
        return NULL;
    }
    Group *g = &groups[g_idx];
    
    char my_onion[ONION_LEN];
    pthread_mutex_lock(&peers_mutex);
    snprintf(my_onion, sizeof(my_onion), "%s", our_onion);
    pthread_mutex_unlock(&peers_mutex);
    
    int member_count = g->member_count;
    char (*onions)[ONION_LEN] = malloc(member_count * ONION_LEN);
    for (int i=0; i<member_count; i++) {
        strncpy(onions[i], g->member_onions[i], ONION_LEN);
    }
    
    // Process local change
    if (args->is_kick) {
        if (strcmp(g->admin_onion, my_onion) != 0) {
            pthread_mutex_unlock(&groups_mutex);
            free(onions);
            free(args);
            return NULL;
        }
        if (remove_member_locked(g, args->target_onion)) {
            // Key rotation on kick
            randombytes_buf(g->group_key, SP_GROUP_KEY_LEN);
            g->epoch++;
            save_group(g);
            
            // Distribute new key to all remaining members (excluding us)
            for (int j = 0; j < g->member_count; j++) {
                if (strcmp(g->member_onions[j], my_onion) != 0) {
                    distribute_group_key_async(g->group_id, g->member_onions[j]);
                }
            }
        }
    } else {
        // Delete group locally since we left
        char path[512];
        snprintf(path, sizeof(path), "%s/%s.meta", GROUPS_DIR, g->group_id);
        unlink(path);
        
        for (int j = g_idx; j < group_count - 1; j++) {
            groups[j] = groups[j + 1];
        }
        group_count--;
    }
    
    pthread_mutex_unlock(&groups_mutex);
    
    for (int i = 0; i < member_count; i++) {
        if (strcmp(onions[i], my_onion) == 0) continue;
        
        int is_online = 0;
        pthread_mutex_lock(&peers_mutex);
        int p_idx = find_peer_index(onions[i]);
        if (p_idx >= 0) {
            is_online = peers[p_idx].is_online;
        }
        pthread_mutex_unlock(&peers_mutex);
        
        if (is_online) {
            char enc_wire[1024] = {0};
            pthread_mutex_lock(&sessions_mutex);
            SecureSession *sess = find_session_locked(onions[i]);
            if (sess && sess->handshake_done) {
                uint8_t plain[128];
                size_t plain_len;
                if (args->is_kick) {
                    plain_len = snprintf((char*)plain, sizeof(plain), "KICK:%s", args->target_onion);
                } else {
                    plain_len = snprintf((char*)plain, sizeof(plain), "LEAVE");
                }
                uint8_t cipher[256];
                int enc_len = sp_encrypt(&sess->sec_session, plain, plain_len, cipher);
                if (enc_len > 0) {
                    char cipher_hex[512];
                    bytes_to_hex(cipher, enc_len, cipher_hex);
                    snprintf(enc_wire, sizeof(enc_wire), "GROUP_CTRL_ENC:%s:%s:%s", args->group_id, my_onion, cipher_hex);
                }
            }
            pthread_mutex_unlock(&sessions_mutex);

            if (enc_wire[0]) {
                int fd = tor_connect(onions[i], 9001);
                if (fd >= 0) {
                    send(fd, enc_wire, strlen(enc_wire), 0);
                    shutdown(fd, SHUT_WR);
                    char dummy[16];
                    while (recv(fd, dummy, sizeof(dummy), 0) > 0) {}
                    close(fd);
                }
            }
        }
    }
    free(onions);
    
    char reply[512];
    if (args->is_kick) {
        snprintf(reply, sizeof(reply), "GROUP_MEMBER_KICKED:%s:%s", args->group_id, args->target_onion);
    } else {
        snprintf(reply, sizeof(reply), "GROUP_LEFT:%s", args->group_id);
    }
    queue_push(reply);
    if (lws_ctx) lws_cancel_service(lws_ctx);
    
    free(args);
    return NULL;
}



void leave_group_async(const char *group_id) {
    LeaveKickArgs *args = malloc(sizeof(LeaveKickArgs));
    if (!args) return;
    strncpy(args->group_id, group_id, sizeof(args->group_id)-1);
    args->group_id[sizeof(args->group_id)-1] = '\0';
    args->is_kick = 0;
    
    pthread_t thread;
    if (pthread_create(&thread, NULL, leave_kick_thread, args) == 0) {
        pthread_detach(thread);
    } else {
        free(args);
    }
}

void kick_member_async(const char *group_id, const char *target_onion) {
    LeaveKickArgs *args = malloc(sizeof(LeaveKickArgs));
    if (!args) return;
    strncpy(args->group_id, group_id, sizeof(args->group_id)-1);
    args->group_id[sizeof(args->group_id)-1] = '\0';
    strncpy(args->target_onion, target_onion, sizeof(args->target_onion)-1);
    args->target_onion[sizeof(args->target_onion)-1] = '\0';
    args->is_kick = 1;
    
    pthread_t thread;
    if (pthread_create(&thread, NULL, leave_kick_thread, args) == 0) {
        pthread_detach(thread);
    } else {
        free(args);
    }
}

void *check_online_thread(void *arg) {
    CheckOnlineArgs *args = (CheckOnlineArgs *)arg;
    printf("check_online_thread: checking online status for %s\n", args->onion);
    fflush(stdout);
    
    // We use a shorter timeout for online status checks to avoid hanging threads for too long
    int fd = tor_connect_no_clear(args->onion, 9001);
    if (fd < 0) {
        printf("check_online_thread: tor_connect_no_clear failed, clearing cache and retrying\n");
        fflush(stdout);
        tor_clear_cache();
        fd = tor_connect_no_clear(args->onion, 9001);
    }
    int online = (fd >= 0) ? 1 : 0;
    if (fd >= 0) {
        close(fd);
    }
    
    update_peer_online_status(args->onion, online);
    free(args);
    return NULL;
}

void *dial_thread(void *arg) {
    DialArgs *args = (DialArgs *)arg;
    printf("dial_thread: started for %s\n", args->onion);
    fflush(stdout);
    int fd = -1;
    int retries = 3;
    while (retries > 0) {
        fd = tor_connect(args->onion, 9001);
        if (fd >= 0) break;
        printf("dial_thread: tor_connect failed, retrying...\n");
        fflush(stdout);
        sleep(2);
        retries--;
    }

    if (fd < 0) {
        printf("dial_thread: tor_connect failed after retries\n");
        fflush(stdout);
        update_peer_online_status(args->onion, 0);
        queue_push("ERROR:dial failed");
    } else {
        printf("dial_thread: connected, sending HANDSHAKE_INIT\n");
        fflush(stdout);
        update_peer_online_status(args->onion, 1);
        uint8_t eph_pk[SP_PUBKEY_LEN];
        uint8_t eph_sk[SP_SECKEY_LEN];
        sp_keygen(eph_pk, eph_sk);

        SecureSession *sess = get_or_create_session(args->onion);
        pthread_mutex_lock(&sessions_mutex);
        memcpy(sess->eph_sk, eph_sk, SP_SECKEY_LEN);
        pthread_mutex_unlock(&sessions_mutex);

        char eph_pk_hex[SP_PUBKEY_LEN * 2 + 1];
        bytes_to_hex(eph_pk, SP_PUBKEY_LEN, eph_pk_hex);
        
        char wire[512];
        pthread_mutex_lock(&peers_mutex);
        snprintf(wire, sizeof(wire), "HANDSHAKE_INIT:%s:%s", our_onion, eph_pk_hex);
        pthread_mutex_unlock(&peers_mutex);
        
        send(fd, wire, strlen(wire), 0);
        
        char reply[256] = {0};
        ssize_t n = recv(fd, reply, sizeof(reply) - 1, 0);
        close(fd);
        if (n <= 0) {
            printf("dial_thread: HANDSHAKE_INIT reply recv failed\n");
            fflush(stdout);
            queue_push("ERROR:dial failed");
        } else {
            printf("dial_thread: dial success, reply: %s\n", reply);
            fflush(stdout);
            
            // Create session to track the outgoing request
            get_or_create_session(args->onion);
            
            char out[ONION_LEN + 24];
            snprintf(out, sizeof(out), "DIALING_PENDING:%s", args->onion);
            queue_push(out);
        }
    }
    if (lws_ctx) {
        printf("dial_thread: cancelling service loop to wake main thread\n");
        fflush(stdout);
        lws_cancel_service(lws_ctx);
    }
    free(args);
    return NULL;
}

typedef struct {
    char onion[ONION_LEN];
} ProcessQueueArgs;

static int do_send_sync(SendArgs *args) {
    printf("do_send_sync: started for %s\n", args->onion);
    fflush(stdout);
    char wire[MAX_PAYLOAD * 2 + 1024];
    int use_encryption = 0;

    pthread_mutex_lock(&sessions_mutex);
    SecureSession *sess = find_session_locked(args->onion);
    if (sess && sess->handshake_done) {
        uint8_t plain[MAX_PAYLOAD];
        size_t plain_len = strlen(args->text);
        memcpy(plain, args->text, plain_len);
        
        uint8_t cipher[MAX_PAYLOAD + SP_NONCE_LEN + SP_MAC_LEN];
        int enc_len = sp_encrypt(&sess->sec_session, plain, plain_len, cipher);
        if (enc_len >= 0) {
            char *cipher_hex = malloc(enc_len * 2 + 1);
            bytes_to_hex(cipher, enc_len, cipher_hex);
            snprintf(wire, sizeof(wire), "MSG_ENC:%s:%s", args->our_onion, cipher_hex);
            free(cipher_hex);
            use_encryption = 1;
        } else {
            printf("do_send_sync: encryption failed\n");
        }
    }
    pthread_mutex_unlock(&sessions_mutex);

    if (!use_encryption) {
        printf("do_send_sync: encryption required but not established\n");
        fflush(stdout);
        queue_push("ERROR:send failed (encryption required)");
        if (lws_ctx) {
            lws_cancel_service(lws_ctx);
        }
        return 0;
    }

    int is_online = 0;
    pthread_mutex_lock(&peers_mutex);
    int idx = find_peer_index(args->onion);
    if (idx >= 0) {
        is_online = peers[idx].is_online;
    }
    pthread_mutex_unlock(&peers_mutex);

    if (!is_online) {
        printf("do_send_sync: peer offline, failing automatically\n");
        fflush(stdout);
        char reply[MAX_PAYLOAD + 100];
        snprintf(reply, sizeof(reply), "ERROR:send failed:%s", args->text);
        queue_push(reply);
        char log_line[MAX_PAYLOAD + 50];
        snprintf(log_line, sizeof(log_line), "HISTORY_FAILED:You:%s", args->text);
        append_to_log(args->onion, log_line);
        if (lws_ctx) lws_cancel_service(lws_ctx);
        return 0;
    } else {
        int fd = -1;
        int retries = 3;
        while (retries > 0) {
            fd = tor_connect(args->onion, 9001);
            if (fd >= 0) break;
            printf("do_send_sync: tor_connect failed, retrying...\n");
            fflush(stdout);
            sleep(2);
            retries--;
        }

        if (fd < 0) {
            printf("do_send_sync: tor_connect failed after retries\n");
            fflush(stdout);
            update_peer_online_status(args->onion, 0);
            
            char reply[MAX_PAYLOAD + 100];
            snprintf(reply, sizeof(reply), "ERROR:send failed:%s", args->text);
            queue_push(reply);
            char log_line[MAX_PAYLOAD + 50];
            snprintf(log_line, sizeof(log_line), "HISTORY_FAILED:You:%s", args->text);
            append_to_log(args->onion, log_line);
            if (lws_ctx) lws_cancel_service(lws_ctx);
            return 0;
        }
        
        if (fd >= 0) {
            printf("do_send_sync: connected, sending MSG (encrypted: %d)\n", use_encryption);
            fflush(stdout);
            update_peer_online_status(args->onion, 1);
            send(fd, wire, strlen(wire), 0);
            shutdown(fd, SHUT_WR);
            char resp[128] = {0};
            int r = recv(fd, resp, sizeof(resp) - 1, 0);
            if (r > 0) resp[r] = '\0';
            char dummy[16];
            while (recv(fd, dummy, sizeof(dummy), 0) > 0) {}
            close(fd);
            
            if (strstr(resp, "ERROR:session not established")) {
                printf("do_send_sync: remote peer rejected session, dialing again\n");
                remove_session(args->onion);
                
                DialArgs *d_args = malloc(sizeof(DialArgs));
                if (d_args) {
                    snprintf(d_args->onion, sizeof(d_args->onion), "%s", args->onion);
                    pthread_t dt;
                    if (pthread_create(&dt, NULL, dial_thread, d_args) == 0) {
                        pthread_detach(dt);
                    } else {
                        free(d_args);
                    }
                }
                
                if (lws_ctx) lws_cancel_service(lws_ctx);
                return 0;
            }
            char reply[MAX_PAYLOAD + 100];
            snprintf(reply, sizeof(reply), "SENT:ok:%s", args->text);
            queue_push(reply);
            char log_line[MAX_PAYLOAD + 50];
            snprintf(log_line, sizeof(log_line), "HISTORY_SENT:You:%s", args->text);
            append_to_log(args->onion, log_line);
            if (lws_ctx) lws_cancel_service(lws_ctx);
            return 1;
        }
    }
    return 0;
}

typedef struct {
    char group_id[33];
    char text[MAX_PAYLOAD];
} SendGroupArgs;

static int do_send_group_sync(SendGroupArgs *args) {
    uint8_t rand_bytes[8];
    randombytes_buf(rand_bytes, 8);
    char msg_id[17];
    bytes_to_hex(rand_bytes, 8, msg_id);

    pthread_mutex_lock(&groups_mutex);
    int g_idx = find_group(args->group_id);
    if (g_idx < 0) {
        pthread_mutex_unlock(&groups_mutex);
        return 0;
    }
    Group *g = &groups[g_idx];
    
    uint8_t plain[MAX_PAYLOAD];
    size_t plain_len = strlen(args->text);
    memcpy(plain, args->text, plain_len);
    
    uint8_t cipher[MAX_PAYLOAD + SP_NONCE_LEN + SP_MAC_LEN];
    int enc_len = sp_encrypt_symmetric(g->group_key, plain, plain_len, cipher);
    if (enc_len < 0) {
        pthread_mutex_unlock(&groups_mutex);
        return 0;
    }
    
    char *cipher_hex = malloc(enc_len * 2 + 1);
    bytes_to_hex(cipher, enc_len, cipher_hex);
    
    char my_onion[ONION_LEN];
    pthread_mutex_lock(&peers_mutex);
    snprintf(my_onion, sizeof(my_onion), "%s", our_onion);
    pthread_mutex_unlock(&peers_mutex);

    char wire[MAX_PAYLOAD * 2 + 1024];
    snprintf(wire, sizeof(wire), "GROUP_MSG_ENC:%s:%s:%u:%s:%s",
             args->group_id, my_onion, g->epoch, msg_id, cipher_hex);
    free(cipher_hex);
    
    for (int i = 0; i < g->member_count; i++) {
        if (strcmp(g->member_onions[i], my_onion) == 0) continue;
        
        int is_online = 0;
        pthread_mutex_lock(&peers_mutex);
        int p_idx = find_peer_index(g->member_onions[i]);
        if (p_idx >= 0) {
            is_online = peers[p_idx].is_online;
        }
        pthread_mutex_unlock(&peers_mutex);
        
        if (is_online) {
            int fd = tor_connect(g->member_onions[i], 9001);
            if (fd >= 0) {
                send(fd, wire, strlen(wire), 0);
                shutdown(fd, SHUT_WR);
                char dummy[16];
                while (recv(fd, dummy, sizeof(dummy), 0) > 0) {}
                close(fd);
            }
        }
    }
    
    group_msg_is_new(g, msg_id);
    pthread_mutex_unlock(&groups_mutex);
    
    char log_line[MAX_PAYLOAD + 50];
    snprintf(log_line, sizeof(log_line), "HISTORY_SENT:You:%s", args->text);
    char path[512];
    snprintf(path, sizeof(path), "/data/group_%s.log", args->group_id);
    FILE *f = fopen(path, "a");
    if (f) {
        fprintf(f, "%s\n", log_line);
        fclose(f);
    }
    
    char reply[MAX_PAYLOAD + 100];
    snprintf(reply, sizeof(reply), "GROUP_SENT:ok:%s:%s", args->group_id, args->text);
    queue_push(reply);
    
    if (lws_ctx) lws_cancel_service(lws_ctx);
    
    return 1;
}

static void *process_send_queue_thread(void *arg) {
    ProcessQueueArgs *args = (ProcessQueueArgs *)arg;
    char onion[ONION_LEN];
    snprintf(onion, sizeof(onion), "%s", args->onion);
    free(args);

    while (1) {
        char path[512];
        char tmppath[512];
        snprintf(path, sizeof(path), "/data/%s.queue", onion);
        snprintf(tmppath, sizeof(tmppath), "/data/%s.queue.tmp", onion);
        
        if (rename(path, tmppath) != 0) {
            pthread_mutex_lock(&peers_mutex);
            int idx = find_peer_index(onion);
            if (idx >= 0) peers[idx].is_sending = 0;
            pthread_mutex_unlock(&peers_mutex);
            break;
        }
        
        FILE *f = fopen(tmppath, "r");
        if (!f) {
            pthread_mutex_lock(&peers_mutex);
            int idx = find_peer_index(onion);
            if (idx >= 0) peers[idx].is_sending = 0;
            pthread_mutex_unlock(&peers_mutex);
            break;
        }
        
        char **msgs = NULL;
        int count = 0;
        char line[MAX_PAYLOAD + 256];
        while (fgets(line, sizeof(line), f)) {
            size_t ln = strlen(line);
            if (ln > 0 && line[ln-1] == '\n') line[ln-1] = '\0';
            if (strlen(line) > 0) {
                msgs = realloc(msgs, sizeof(char*) * (count + 1));
                msgs[count++] = strdup(line);
            }
        }
        fclose(f);
        unlink(tmppath);
        
        if (count == 0) {
            pthread_mutex_lock(&peers_mutex);
            int idx = find_peer_index(onion);
            if (idx >= 0) peers[idx].is_sending = 0;
            pthread_mutex_unlock(&peers_mutex);
            break;
        }

        int stop_processing = 0;
        
        for (int i = 0; i < count; i++) {
            if (stop_processing) {
                append_to_queue(onion, msgs[i]);
                free(msgs[i]);
                continue;
            }
            
            remove_failed_from_log(onion, msgs[i]);
            
            SendArgs s_args;
            snprintf(s_args.onion, sizeof(s_args.onion), "%s", onion);
            snprintf(s_args.text, sizeof(s_args.text), "%s", msgs[i]);
            pthread_mutex_lock(&peers_mutex);
            snprintf(s_args.our_onion, sizeof(s_args.our_onion), "%s", our_onion);
            pthread_mutex_unlock(&peers_mutex);

            int success = do_send_sync(&s_args);
            if (!success) {
                stop_processing = 1;
                append_to_queue(onion, msgs[i]);
            }
            free(msgs[i]);
        }
        free(msgs);
        
        if (stop_processing) {
            pthread_mutex_lock(&peers_mutex);
            int idx = find_peer_index(onion);
            if (idx >= 0) peers[idx].is_sending = 0;
            pthread_mutex_unlock(&peers_mutex);
            break;
        }
    }
    return NULL;
}

void process_send_queue(const char *onion) {
    pthread_mutex_lock(&peers_mutex);
    int idx = find_peer_index(onion);
    if (idx >= 0) {
        if (peers[idx].is_sending) {
            pthread_mutex_unlock(&peers_mutex);
            return;
        }
        peers[idx].is_sending = 1;
    }
    pthread_mutex_unlock(&peers_mutex);

    ProcessQueueArgs *args = malloc(sizeof(ProcessQueueArgs));
    if (args) {
        snprintf(args->onion, sizeof(args->onion), "%s", onion);
        pthread_t thread;
        if (pthread_create(&thread, NULL, process_send_queue_thread, args) == 0) {
            pthread_detach(thread);
        } else {
            free(args);
            pthread_mutex_lock(&peers_mutex);
            idx = find_peer_index(onion);
            if (idx >= 0) peers[idx].is_sending = 0;
            pthread_mutex_unlock(&peers_mutex);
        }
    }
}

static void *process_group_send_queue_thread(void *arg) {
    SendGroupArgs *args = (SendGroupArgs *)arg;
    do_send_group_sync(args);
    free(args);
    return NULL;
}

void process_group_send_queue(const char *group_id, const char *text) {
    SendGroupArgs *args = malloc(sizeof(SendGroupArgs));
    if (args) {
        snprintf(args->group_id, sizeof(args->group_id), "%s", group_id);
        snprintf(args->text, sizeof(args->text), "%s", text);
        pthread_t thread;
        if (pthread_create(&thread, NULL, process_group_send_queue_thread, args) == 0) {
            pthread_detach(thread);
        } else {
            free(args);
        }
    }
}

void *accept_thread(void *arg) {
    AcceptArgs *args = (AcceptArgs *)arg;
    printf("accept_thread: started for %s\n", args->onion);
    fflush(stdout);
    
    int fd = tor_connect(args->onion, 9001);
    if (fd < 0) {
        printf("accept_thread: tor_connect failed to %s\n", args->onion);
        fflush(stdout);
        queue_push("ERROR:handshake accept delivery failed");
    } else {
        char wire[512];
        pthread_mutex_lock(&peers_mutex);
        snprintf(wire, sizeof(wire), "HANDSHAKE_ACCEPT:%s:%s", our_onion, args->eph_pk_hex);
        pthread_mutex_unlock(&peers_mutex);
        
        send(fd, wire, strlen(wire), 0);
        shutdown(fd, SHUT_WR);
        char dummy[16];
        while (recv(fd, dummy, sizeof(dummy), 0) > 0) {}
        close(fd);
        printf("accept_thread: sent HANDSHAKE_ACCEPT to %s\n", args->onion);
        fflush(stdout);
    }
    if (lws_ctx) {
        lws_cancel_service(lws_ctx);
    }
    free(args);
    return NULL;
}

void *reject_thread(void *arg) {
    RejectArgs *args = (RejectArgs *)arg;
    printf("reject_thread: started for %s\n", args->onion);
    fflush(stdout);
    
    int fd = tor_connect(args->onion, 9001);
    if (fd < 0) {
        printf("reject_thread: tor_connect failed to %s\n", args->onion);
        fflush(stdout);
    } else {
        char wire[512];
        pthread_mutex_lock(&peers_mutex);
        snprintf(wire, sizeof(wire), "HANDSHAKE_REJECT:%s", our_onion);
        pthread_mutex_unlock(&peers_mutex);
        
        send(fd, wire, strlen(wire), 0);
        shutdown(fd, SHUT_WR);
        char dummy[16];
        while (recv(fd, dummy, sizeof(dummy), 0) > 0) {}
        close(fd);
        printf("reject_thread: sent HANDSHAKE_REJECT to %s\n", args->onion);
        fflush(stdout);
    }
    if (lws_ctx) {
        lws_cancel_service(lws_ctx);
    }
    free(args);
    return NULL;
}
