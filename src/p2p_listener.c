#include "p2p_listener.h"
#include "config.h"
#include "sessions.h"
#include "peers.h"
#include "queue.h"
#include "utils.h"
#include "file_sharing.h"
#include "groups.h"
#include "network_threads.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>
#include <poll.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>

int setup_p2p_listener(void)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) { perror("socket"); return -1; }

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family      = AF_INET;
    if (getenv("MOCK_TOR") != NULL) {
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
    } else {
        addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    }
    addr.sin_port        = htons(9001);

    if (bind(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind :9001"); close(fd); return -1;
    }
    if (listen(fd, 5) < 0) {
        perror("listen :9001"); close(fd); return -1;
    }

    printf("P2P listener successfully set up on port 9001\n");
    fflush(stdout);
    return fd;
}

void *p2p_listener_thread(void *arg)
{
    struct lws_context *context = (struct lws_context *)arg;
    struct pollfd pfd;
    pfd.fd = p2p_listen_fd;
    pfd.events = POLLIN;

    printf("p2p_listener_thread: started\n");
    fflush(stdout);

    while (!interrupted) {
        int ret = poll(&pfd, 1, 500); // 500ms timeout
        if (ret < 0) {
            if (errno == EINTR) continue;
            printf("p2p_listener_thread: poll error %d\n", errno);
            fflush(stdout);
            break;
        }
        if (ret == 0) {
            continue;
        }
        if (pfd.revents & POLLIN) {
            struct sockaddr_in peer_addr;
            socklen_t addr_len = sizeof(peer_addr);
            int peer_fd = accept(p2p_listen_fd, (struct sockaddr *)&peer_addr, &addr_len);
            if (peer_fd < 0) {
                printf("p2p_listener_thread: accept failed\n");
                fflush(stdout);
                continue;
            }

            printf("p2p_listener_thread: accepted incoming connection\n");
            fflush(stdout);

            struct timeval tv = {2, 0};
            setsockopt(peer_fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));

            char *buf = calloc(1, MAX_PAYLOAD * 4);
            if (!buf) {
                close(peer_fd);
                continue;
            }
            
            ssize_t n = recv(peer_fd, buf, MAX_PAYLOAD * 4 - 1, 0);
            if (n <= 0) { 
                printf("p2p_listener_thread: recv failed or empty\n");
                fflush(stdout);
                close(peer_fd);
                free(buf);
                continue; 
            }
            
            // if it's not a file, read until EOF or buffer is full to avoid truncating large MSG_ENC
            if (strncmp(buf, "FILE:", 5) != 0 && strncmp(buf, "FILE_ENC:", 9) != 0) {
                size_t total = n;
                while (total < MAX_PAYLOAD * 4 - 1) {
                    ssize_t r = recv(peer_fd, buf + total, MAX_PAYLOAD * 4 - 1 - total, 0);
                    if (r <= 0) break;
                    total += r;
                }
                n = total;
            }

            buf[n] = '\0';
            while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r' || buf[n - 1] == ' ' || buf[n - 1] == '\t')) {
                buf[n - 1] = '\0';
                n--;
            }
            printf("p2p_listener_thread: received data of length %zd\n", n);
            fflush(stdout);

            if (strncmp(buf, "HANDSHAKE_INIT:", 15) == 0) {
                char *sep = strchr(buf + 15, ':');
                if (sep) {
                    char sender[ONION_LEN] = {0};
                    size_t slen = sep - (buf + 15);
                    if (slen >= ONION_LEN) slen = ONION_LEN - 1;
                    memcpy(sender, buf + 15, slen);
                    
                    const char *eph_pk_hex = sep + 1;
                    
                    update_peer_online_status(sender, 1);
                    
                    SecureSession *sess = get_or_create_session(sender);
                    if (sess) {
                        if (hex_to_bytes(eph_pk_hex, sess->peer_eph_pk, SP_PUBKEY_LEN) == SP_PUBKEY_LEN) {
                            send(peer_fd, "HANDSHAKE_RECEIVED\n", 19, 0);
                            
                            int in_contacts = 0;
                            char contact_name[NAME_LEN] = {0};
                            pthread_mutex_lock(&peers_mutex);
                            int peer_idx = find_peer_index(sender);
                            if (peer_idx >= 0) {
                                in_contacts = 1;
                                snprintf(contact_name, sizeof(contact_name), "%s", peers[peer_idx].name);
                            }
                            pthread_mutex_unlock(&peers_mutex);

                            if (in_contacts) {
                                uint8_t eph_pk[SP_PUBKEY_LEN];
                                sp_keygen(eph_pk, sess->eph_sk);

                                pthread_mutex_lock(&sessions_mutex);
                                int derive_ok = (sp_derive(sess->peer_eph_pk, sess->eph_sk, &sess->sec_session) == 0);
                                if (derive_ok) {
                                    sess->handshake_done = 1;
                                    sess->handshake_in_progress = 0;
                                }
                                pthread_mutex_unlock(&sessions_mutex);

                                if (derive_ok) {
                                    AcceptArgs *a_args = malloc(sizeof(AcceptArgs));
                                    if (a_args) {
                                        snprintf(a_args->onion, sizeof(a_args->onion), "%s", sender);
                                        snprintf(a_args->name, sizeof(a_args->name), "%s", contact_name);
                                        bytes_to_hex(eph_pk, SP_PUBKEY_LEN, a_args->eph_pk_hex);
                                        pthread_t thread;
                                        if (pthread_create(&thread, NULL, accept_thread, a_args) == 0) {
                                            pthread_detach(thread);
                                        } else {
                                            free(a_args);
                                        }
                                    }

                                    char reply[ONION_LEN + NAME_LEN + 32];
                                    snprintf(reply, sizeof(reply), "HANDSHAKE_COMPLETE:%s:%s", sender, contact_name);
                                    queue_push(reply);
                                    process_send_queue(sender);
                                    printf("p2p_listener_thread: queued HANDSHAKE_COMPLETE (auto-accepted), cancelling service\n");
                                    fflush(stdout);
                                    if (context) {
                                        lws_cancel_service(context);
                                    }
                                } else {
                                    printf("p2p_listener_thread: key derivation failed for auto-accept\n");
                                }
                            } else {
                                char out[ONION_LEN + 32];
                                snprintf(out, sizeof(out), "DIAL_REQUEST:%s", sender);
                                queue_push(out);
                                printf("p2p_listener_thread: queued DIAL_REQUEST, cancelling service\n");
                                fflush(stdout);
                                if (context) {
                                    lws_cancel_service(context);
                                }
                            }
                        } else {
                            printf("p2p_listener_thread: invalid peer pubkey hex\n");
                            send(peer_fd, "ERROR:invalid public key\n", 25, 0);
                        }
                    }
                }
            } else if (strncmp(buf, "HANDSHAKE_ACCEPT:", 17) == 0) {
                char *sep = strchr(buf + 17, ':');
                if (sep) {
                    char sender[ONION_LEN] = {0};
                    size_t slen = sep - (buf + 17);
                    if (slen >= ONION_LEN) slen = ONION_LEN - 1;
                    memcpy(sender, buf + 17, slen);
                    
                    const char *eph_pk_hex = sep + 1;
                    
                    update_peer_online_status(sender, 1);
                    
                    SecureSession *sess = get_or_create_session(sender);
                    if (sess) {
                        if (hex_to_bytes(eph_pk_hex, sess->peer_eph_pk, SP_PUBKEY_LEN) == SP_PUBKEY_LEN) {
                            pthread_mutex_lock(&sessions_mutex);
                            int derive_ok = (sp_derive(sess->peer_eph_pk, sess->eph_sk, &sess->sec_session) == 0);
                            if (derive_ok) {
                                sess->handshake_done = 1;
                                sess->handshake_in_progress = 0;
                            }
                            pthread_mutex_unlock(&sessions_mutex);

                            if (derive_ok) {
                                send(peer_fd, "HANDSHAKE_OK\n", 13, 0);
                                
                                char display[NAME_LEN];
                                peer_display_safe(sender, display, sizeof(display));
                                
                                char out[ONION_LEN + NAME_LEN + 32];
                                snprintf(out, sizeof(out), "HANDSHAKE_COMPLETE:%s:%s", sender, display);
                                queue_push(out);
                                process_send_queue(sender);
                                printf("p2p_listener_thread: queued HANDSHAKE_COMPLETE, cancelling service\n");
                                fflush(stdout);
                                
                                process_send_queue(sender);
                                
                                if (context) {
                                    lws_cancel_service(context);
                                }
                            } else {
                                send(peer_fd, "ERROR:key derivation failed\n", 28, 0);
                            }
                        } else {
                            send(peer_fd, "ERROR:invalid public key\n", 25, 0);
                        }
                    }
                }
            } else if (strncmp(buf, "HANDSHAKE_REJECT:", 17) == 0) {
                char sender[ONION_LEN] = {0};
                snprintf(sender, sizeof(sender), "%s", buf + 17);
                size_t slen = strlen(sender);
                if (slen > 0 && sender[slen - 1] == '\n') sender[slen - 1] = '\0';
                
                update_peer_online_status(sender, 1);
                
                remove_session(sender);
                
                send(peer_fd, "REJECT_OK\n", 10, 0);
                
                char out[ONION_LEN + 32];
                snprintf(out, sizeof(out), "REJECTED:%s", sender);
                queue_push(out);
                printf("p2p_listener_thread: queued REJECTED, cancelling service\n");
                fflush(stdout);
                if (context) {
                    lws_cancel_service(context);
                }
            } else if (strncmp(buf, "MSG_ENC:", 8) == 0) {
                char *sep = strchr(buf + 8, ':');
                if (sep) {
                    char sender[ONION_LEN] = {0};
                    size_t slen = sep - (buf + 8);
                    if (slen >= ONION_LEN) slen = ONION_LEN - 1;
                    memcpy(sender, buf + 8, slen);
                    const char *cipher_hex = sep + 1;
                    
                    update_peer_online_status(sender, 1);
                    
                    pthread_mutex_lock(&sessions_mutex);
                    SecureSession *sess = find_session_locked(sender);
                    if (sess && sess->handshake_done) {
                        size_t ch_len = strlen(cipher_hex);
                        uint8_t *cipher = malloc(ch_len / 2 + 1);
                        int cipher_len = hex_to_bytes(cipher_hex, cipher, ch_len / 2);
                        if (cipher_len > 0) {
                            uint8_t *plain = malloc(cipher_len + 1);
                            int plain_len = sp_decrypt(&sess->sec_session, cipher, cipher_len, plain);
                            if (plain_len >= 0) {
                                plain[plain_len] = '\0';
                                
                                char display[ONION_LEN + NAME_LEN + 10];
                                peer_display_safe(sender, display, sizeof(display));
                                
                                char out[MAX_PAYLOAD + 1024];
                                snprintf(out, sizeof(out), "RECV:%s:%s", display, (char *)plain);
                                queue_push(out);
                                char log_line[MAX_PAYLOAD + ONION_LEN + 50];
                                snprintf(log_line, sizeof(log_line), "HISTORY_RECV:%s:%s", display, (char *)plain);
                                append_to_log(sender, log_line);
                                printf("p2p_listener_thread: queued RECV, cancelling service\n");
                                fflush(stdout);
                                if (context) {
                                    lws_cancel_service(context);
                                }
                            } else {
                                printf("p2p_listener_thread: decryption failed\n");
                            }
                            free(plain);
                        } else {
                            printf("p2p_listener_thread: invalid cipher hex\n");
                        }
                        free(cipher);
                    } else {
                        printf("p2p_listener_thread: MSG_ENC received but no secure session with %s\n", sender);
                        send(peer_fd, "ERROR:session not established\n", 30, 0);
                    }
                    pthread_mutex_unlock(&sessions_mutex);
                }
            } else if (strncmp(buf, "GROUP_KEY_ENC:", 14) == 0) {
                char *p_group_id = buf + 14;
                char *p_epoch = strchr(p_group_id, ':');
                if (p_epoch) {
                    *p_epoch = '\0'; p_epoch++;
                    char *p_name_b64 = strchr(p_epoch, ':');
                    if (p_name_b64) {
                        *p_name_b64 = '\0'; p_name_b64++;
                        char *p_sender = strchr(p_name_b64, ':');
                        if (p_sender) {
                            *p_sender = '\0'; p_sender++;
                            char *p_cipher = strchr(p_sender, ':');
                            if (p_cipher) {
                                *p_cipher = '\0'; p_cipher++;
                                
                                uint32_t epoch = atoi(p_epoch);
                                
                                pthread_mutex_lock(&sessions_mutex);
                                SecureSession *sess = find_session_locked(p_sender);
                                if (sess && sess->handshake_done) {
                                    size_t ch_len = strlen(p_cipher);
                                    uint8_t *cipher = malloc(ch_len / 2 + 1);
                                    int cipher_len = hex_to_bytes(p_cipher, cipher, ch_len / 2);
                                    if (cipher_len > 0) {
                                        uint8_t group_key[SP_GROUP_KEY_LEN + 32];
                                        int key_len = sp_decrypt(&sess->sec_session, cipher, cipher_len, group_key);
                                        if (key_len == SP_GROUP_KEY_LEN) {
                                            pthread_mutex_unlock(&sessions_mutex);
                                            
                                            pthread_mutex_lock(&groups_mutex);
                                            int g_idx = find_group(p_group_id);
                                            if (g_idx < 0 && group_count < MAX_GROUPS) {
                                                g_idx = group_count++;
                                                Group *g = &groups[g_idx];
                                                memset(g, 0, sizeof(Group));
                                                strncpy(g->group_id, p_group_id, sizeof(g->group_id)-1);
                                                
                                                char name[NAME_LEN];
                                                lws_b64_decode_string(p_name_b64, name, sizeof(name));
                                                strncpy(g->name, name, sizeof(g->name)-1);
                                                
                                                memcpy(g->group_key, group_key, SP_GROUP_KEY_LEN);
                                                g->epoch = epoch;
                                                g->is_admin = 0;
                                                strncpy(g->admin_onion, p_sender, ONION_LEN - 1);
                                                g->admin_onion[ONION_LEN - 1] = '\0';
                                                
                                                add_member_locked(g, p_sender);
                                                add_member_locked(g, our_onion);
                                                pthread_mutex_unlock(&groups_mutex);
                                                
                                                save_group(g);
                                                
                                                char display[NAME_LEN];
                                                peer_display_safe(p_sender, display, sizeof(display));
                                                
                                                char ui_msg[512];
                                                snprintf(ui_msg, sizeof(ui_msg), "GROUP_CREATED:%s:%s", p_group_id, g->name);
                                                queue_push(ui_msg);
                                                
                                                if (context) lws_cancel_service(context);
                                                printf("p2p_listener_thread: received and persisted group key for %s\n", p_group_id);
                                            } else if (g_idx >= 0) {
                                                Group *g = &groups[g_idx];
                                                if (epoch > g->epoch && strcmp(g->admin_onion, p_sender) == 0) {
                                                    memcpy(g->group_key, group_key, SP_GROUP_KEY_LEN);
                                                    g->epoch = epoch;
                                                    save_group(g);
                                                    printf("p2p_listener_thread: updated group key for %s\n", p_group_id);
                                                }
                                                pthread_mutex_unlock(&groups_mutex);
                                            } else {
                                                pthread_mutex_unlock(&groups_mutex);
                                            }
                                        } else {
                                            pthread_mutex_unlock(&sessions_mutex);
                                            printf("p2p_listener_thread: failed to decrypt group key\n");
                                        }
                                    } else {
                                        pthread_mutex_unlock(&sessions_mutex);
                                    }
                                    free(cipher);
                                } else {
                                    pthread_mutex_unlock(&sessions_mutex);
                                    printf("p2p_listener_thread: ignored GROUP_KEY_ENC, no session with %s\n", p_sender);
                                }
                            }
                        }
                    }
                }
            } else if (strncmp(buf, "GROUP_CTRL_ENC:", 15) == 0) {
                char *p_group_id = buf + 15;
                char *p_sender = strchr(p_group_id, ':');
                if (p_sender) {
                    *p_sender = '\0'; p_sender++;
                    char *p_cipher = strchr(p_sender, ':');
                    if (p_cipher) {
                        *p_cipher = '\0'; p_cipher++;
                        
                        pthread_mutex_lock(&sessions_mutex);
                        SecureSession *sess = find_session_locked(p_sender);
                        if (sess && sess->handshake_done) {
                            size_t ch_len = strlen(p_cipher);
                            uint8_t *cipher = malloc(ch_len / 2 + 1);
                            int cipher_len = hex_to_bytes(p_cipher, cipher, ch_len / 2);
                            if (cipher_len > 0) {
                                uint8_t plain[128];
                                int plain_len = sp_decrypt(&sess->sec_session, cipher, cipher_len, plain);
                                if (plain_len > 0) {
                                    plain[plain_len] = '\0';
                                    pthread_mutex_unlock(&sessions_mutex);
                                    
                                    pthread_mutex_lock(&groups_mutex);
                                    int g_idx = find_group(p_group_id);
                                    if (g_idx >= 0) {
                                        Group *g = &groups[g_idx];
                                        
                                        if (strncmp((char*)plain, "KICK:", 5) == 0) {
                                            char *p_target = (char*)plain + 5;
                                            if (strcmp(g->admin_onion, p_sender) == 0) {
                                                if (remove_member_locked(g, p_target)) {
                                                    save_group(g);
                                                    
                                                    char display[NAME_LEN];
                                                    peer_display_safe(p_target, display, sizeof(display));
                                                    char log_line[MAX_PAYLOAD + 50];
                                                    snprintf(log_line, sizeof(log_line), "HISTORY_INFO:%s was kicked", display);
                                                    char path[512];
                                                    snprintf(path, sizeof(path), "/data/group_%s.log", p_group_id);
                                                    FILE *f = fopen(path, "a");
                                                    if (f) {
                                                        fprintf(f, "%s\n", log_line);
                                                        fclose(f);
                                                    }
                                                    
                                                    char ui_msg[MAX_PAYLOAD + 100];
                                                    snprintf(ui_msg, sizeof(ui_msg), "GROUP_MEMBER_KICKED:%s:%s", p_group_id, p_target);
                                                    queue_push(ui_msg);
                                                    if (context) lws_cancel_service(context);
                                                }
                                            }
                                        } else if (strcmp((char*)plain, "LEAVE") == 0) {
                                            if (remove_member_locked(g, p_sender)) {
                                                save_group(g);
                                                
                                                char display[NAME_LEN];
                                                peer_display_safe(p_sender, display, sizeof(display));
                                                char log_line[MAX_PAYLOAD + 50];
                                                snprintf(log_line, sizeof(log_line), "HISTORY_INFO:%s left the group", display);
                                                char path[512];
                                                snprintf(path, sizeof(path), "/data/group_%s.log", p_group_id);
                                                FILE *f = fopen(path, "a");
                                                if (f) {
                                                    fprintf(f, "%s\n", log_line);
                                                    fclose(f);
                                                }
                                                
                                                char ui_msg[MAX_PAYLOAD + 100];
                                                snprintf(ui_msg, sizeof(ui_msg), "GROUP_MEMBER_LEFT:%s:%s", p_group_id, p_sender);
                                                queue_push(ui_msg);
                                                if (context) lws_cancel_service(context);
                                            }
                                        }
                                    }
                                    pthread_mutex_unlock(&groups_mutex);
                                } else {
                                    pthread_mutex_unlock(&sessions_mutex);
                                }
                                free(cipher);
                            } else {
                                pthread_mutex_unlock(&sessions_mutex);
                                free(cipher);
                            }
                        } else {
                            pthread_mutex_unlock(&sessions_mutex);
                        }
                    }
                }
            } else if (strncmp(buf, "GROUP_MSG_ENC:", 14) == 0) {
                char *p_group_id = buf + 14;
                char *p_sender = strchr(p_group_id, ':');
                if (p_sender) {
                    *p_sender = '\0'; p_sender++;
                    char *p_epoch = strchr(p_sender, ':');
                    if (p_epoch) {
                        *p_epoch = '\0'; p_epoch++;
                        char *p_msg_id = strchr(p_epoch, ':');
                        if (p_msg_id) {
                            *p_msg_id = '\0'; p_msg_id++;
                            char *p_cipher = strchr(p_msg_id, ':');
                            if (p_cipher) {
                                *p_cipher = '\0'; p_cipher++;
                                uint32_t epoch = atoi(p_epoch);
                            
                            pthread_mutex_lock(&groups_mutex);
                            int g_idx = find_group(p_group_id);
                            if (g_idx >= 0) {
                                Group *g = &groups[g_idx];
                                if (epoch == g->epoch && group_msg_is_new(g, p_msg_id)) {
                                    uint8_t group_key[SP_GROUP_KEY_LEN];
                                    memcpy(group_key, g->group_key, SP_GROUP_KEY_LEN);
                                    pthread_mutex_unlock(&groups_mutex);
                                    
                                    size_t ch_len = strlen(p_cipher);
                                    uint8_t *cipher = malloc(ch_len / 2 + 1);
                                    int cipher_len = hex_to_bytes(p_cipher, cipher, ch_len / 2);
                                    
                                    if (cipher_len > 0) {
                                        uint8_t plain[MAX_PAYLOAD];
                                        int plain_len = sp_decrypt_symmetric(group_key, cipher, cipher_len, plain);
                                        if (plain_len >= 0 && plain_len < MAX_PAYLOAD) {
                                            plain[plain_len] = '\0';
                                            
                                            char display[NAME_LEN];
                                            peer_display_safe(p_sender, display, sizeof(display));
                                            
                                            char log_line[MAX_PAYLOAD + 50];
                                            snprintf(log_line, sizeof(log_line), "HISTORY_RECV:%s:%s", display, plain);
                                            
                                            char path[512];
                                            snprintf(path, sizeof(path), "/data/group_%s.log", p_group_id);
                                            FILE *f = fopen(path, "a");
                                            if (f) {
                                                fprintf(f, "%s\n", log_line);
                                                fclose(f);
                                            }
                                            
                                            char ui_msg[MAX_PAYLOAD + 100];
                                            snprintf(ui_msg, sizeof(ui_msg), "RECV_GROUP:%s:%s:%s", p_group_id, display, plain);
                                            queue_push(ui_msg);
                                            
                                            if (context) lws_cancel_service(context);
                                            
                                            re_flood_group_msg_async(p_group_id, p_sender, epoch, p_msg_id, p_cipher);
                                        }
                                    }
                                    free(cipher);
                                } else {
                                    pthread_mutex_unlock(&groups_mutex);
                                }
                            } else {
                                pthread_mutex_unlock(&groups_mutex);
                            }
                        }
                        }
                    }
                }
            } else if (strncmp(buf, "MSG:", 4) == 0) {
                printf("p2p_listener_thread: ignored unencrypted MSG from sender\n");
                fflush(stdout);
            } else if (strncmp(buf, "FILE:", 5) == 0 || strncmp(buf, "FILE_ENC:", 9) == 0) {
                int is_enc = (strncmp(buf, "FILE_ENC:", 9) == 0);
                const char *start = is_enc ? buf + 9 : buf + 5;
                char *p1 = strchr(start, ':');
                char display[ONION_LEN + NAME_LEN + 10] = {0};
                if (p1) {
                    char sender[ONION_LEN] = {0};
                    size_t slen = p1 - start;
                    if (slen >= ONION_LEN) slen = ONION_LEN - 1;
                    memcpy(sender, start, slen);
                    update_peer_online_status(sender, 1);
                    peer_display_safe(sender, display, sizeof(display));
                }
                file_share_handle_p2p(peer_fd, buf, n, display[0] ? display : NULL);
            } else {
                printf("p2p_listener_thread: ignored unknown or unencrypted message\n");
                fflush(stdout);
            }
            close(peer_fd);
            free(buf);
        }
    }
    printf("p2p_listener_thread: exiting\n");
    fflush(stdout);
    return NULL;
}
