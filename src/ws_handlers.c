#include "ws_handlers.h"
#include "config.h"
#include "peers.h"
#include "sessions.h"
#include "network_threads.h"
#include "queue.h"
#include "tor_utils.h"
#include "utils.h"
#include "file_sharing.h"
#include "groups.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

void ws_reply(const char *msg)
{
    queue_push(msg);
    if (ws_client) lws_callback_on_writable(ws_client);
}

static void build_peers_json(char *out, size_t outlen)
{
    size_t pos = 0;
    pos += snprintf(out + pos, outlen - pos, "PEERS:[");
    for (int i = 0; i < peer_count && pos < outlen - 2; i++) {
        if (i > 0) out[pos++] = ',';
        pos += snprintf(out + pos, outlen - pos,
                        "{\"name\":\"%s\",\"onion\":\"%s\"}",
                        peers[i].name, peers[i].onion);
    }
    if (pos < outlen - 1) out[pos++] = ']';
    out[pos] = '\0';
}

static int send_text_response(struct lws *wsi, const char *body)
{
    unsigned char buf[LWS_PRE + 512];
    unsigned char *p   = &buf[LWS_PRE];
    unsigned char *end = &buf[sizeof(buf) - 1];

    if (lws_add_http_common_headers(wsi, HTTP_STATUS_OK, "text/plain",
                                    strlen(body), &p, end))
        return -1;
    if (lws_finalize_write_http_header(wsi, buf + LWS_PRE, &p, end))
        return -1;
    if (lws_write(wsi, (unsigned char *)body, strlen(body),
                  LWS_WRITE_HTTP_FINAL) < 0)
        return -1;
    return lws_http_transaction_completed(wsi) ? -1 : 0;
}

static int callback_http(struct lws *wsi, enum lws_callback_reasons reason, void *user, void *in, size_t len)
{
    if (reason == LWS_CALLBACK_HTTP) {
        char uri[256];
        lws_hdr_copy(wsi, uri, sizeof(uri), WSI_TOKEN_GET_URI);
        printf("HTTP request: %s\n", uri);
        fflush(stdout);
        if (strcmp(uri, "/hostname") == 0) {
            if (!tor_started) {
                if (getenv("MOCK_TOR") != NULL) {
                    tor_started = 1;
                } else {
                    unlink("/app/tor_data/tor.log");
                    system("tor -f /app/docker/torrc 2>&1 | tee /app/tor_data/tor.log &");
                    tor_started = 1;
                }
            }
            if (tor_is_bootstrapped()) {
                load_our_onion();
                return send_text_response(wsi, *our_onion ? our_onion : "not available");
            } else {
                int pct = get_tor_bootstrap_percent();
                char buf[64];
                snprintf(buf, sizeof(buf), "BOOTSTRAP:%d", pct);
                return send_text_response(wsi, buf);
            }
        }
    } else if (reason == LWS_CALLBACK_EVENT_WAIT_CANCELLED) {
        if (ws_client) {
            lws_callback_on_writable(ws_client);
        }
    }
    return lws_callback_http_dummy(wsi, reason, user, in, len);
}

static int callback_ws(struct lws *wsi, enum lws_callback_reasons reason, void *user, void *in, size_t len)
{
    (void)user;

    switch (reason) {

    case LWS_CALLBACK_ESTABLISHED:
        printf("WebSocket Callback: browser connected\n");
        fflush(stdout);
        ws_client = wsi;
        lws_callback_on_writable(wsi);
        break;

    case LWS_CALLBACK_CLOSED:
        printf("WebSocket Callback: browser disconnected\n");
        fflush(stdout);
        ws_client = NULL;
        break;

    case LWS_CALLBACK_RECEIVE: {
        if (len >= MAX_PAYLOAD) len = MAX_PAYLOAD - 1;
        char msg[MAX_PAYLOAD];
        memcpy(msg, in, len);
        msg[len] = '\0';
        printf("WebSocket Callback: received message: %s\n", msg);
        fflush(stdout);

        char reply[MAX_PAYLOAD];
        if (file_share_ws_receive(msg, len, wsi, our_onion, reply, sizeof(reply))) {
            if (reply[0] != '\0') {
                ws_reply(reply);
            }
            lws_callback_on_writable(wsi);
            break;
        }

        if (strncmp(msg, "DIAL:", 5) == 0) {
            DialArgs *args = malloc(sizeof(DialArgs));
            if (args) {
                size_t olen = len - 5;
                if (olen >= sizeof(args->onion)) olen = sizeof(args->onion) - 1;
                memcpy(args->onion, msg + 5, olen);
                args->onion[olen] = '\0';

                pthread_t thread;
                if (pthread_create(&thread, NULL, dial_thread, args) == 0) {
                    pthread_detach(thread);
                } else {
                    free(args);
                    ws_reply("ERROR:dial thread creation failed");
                    lws_callback_on_writable(wsi);
                }
            } else {
                ws_reply("ERROR:out of memory");
                lws_callback_on_writable(wsi);
            }

        } else if (strncmp(msg, "ACCEPT:", 7) == 0) {
            char *sep = strchr(msg + 7, ':');
            char onion[ONION_LEN] = {0};
            char name[NAME_LEN] = {0};
            if (sep) {
                size_t olen = sep - (msg + 7);
                if (olen >= ONION_LEN) olen = ONION_LEN - 1;
                memcpy(onion, msg + 7, olen);
                snprintf(name, sizeof(name), "%s", sep + 1);
            } else {
                snprintf(onion, sizeof(onion), "%s", msg + 7);
            }

            SecureSession *sess = get_or_create_session(onion);
            if (sess) {
                uint8_t eph_pk[SP_PUBKEY_LEN];
                sp_keygen(eph_pk, sess->eph_sk);

                pthread_mutex_lock(&sessions_mutex);
                int derive_ok = (sp_derive(sess->peer_eph_pk, sess->eph_sk, &sess->sec_session) == 0);
                char pk_hex_temp[SP_PUBKEY_LEN * 2 + 1] = {0};
                if (derive_ok) {
                    sess->handshake_done = 1;
                    sess->handshake_in_progress = 0;
                    bytes_to_hex(sess->peer_pk, SP_PUBKEY_LEN, pk_hex_temp);
                }
                pthread_mutex_unlock(&sessions_mutex);

                if (derive_ok) {
                    if (strlen(name) > 0 && contact_field_is_valid(name)) {
                        pthread_mutex_lock(&peers_mutex);
                        int index = find_peer_index(onion);
                        if (index < 0 && peer_count < MAX_PEERS) {
                            index = peer_count++;
                            snprintf(peers[index].name, NAME_LEN, "%s", name);
                            snprintf(peers[index].onion, ONION_LEN, "%s", onion);
                            snprintf(peers[index].peer_pk_hex, sizeof(peers[index].peer_pk_hex), "%s", pk_hex_temp);
                            save_peers();
                        } else if (index >= 0) {
                            snprintf(peers[index].name, NAME_LEN, "%s", name);
                            snprintf(peers[index].peer_pk_hex, sizeof(peers[index].peer_pk_hex), "%s", pk_hex_temp);
                            save_peers();
                        }
                        pthread_mutex_unlock(&peers_mutex);
                    }

                    AcceptArgs *a_args = malloc(sizeof(AcceptArgs));
                    if (a_args) {
                        snprintf(a_args->onion, sizeof(a_args->onion), "%s", onion);
                        snprintf(a_args->name, sizeof(a_args->name), "%s", name);
                        bytes_to_hex(eph_pk, SP_PUBKEY_LEN, a_args->eph_pk_hex);
                        pthread_t thread;
                        if (pthread_create(&thread, NULL, accept_thread, a_args) == 0) {
                            pthread_detach(thread);
                        } else {
                            free(a_args);
                        }
                    }

                    char display[NAME_LEN];
                    pthread_mutex_lock(&peers_mutex);
                    int idx = find_peer_index(onion);
                    if (idx >= 0) {
                        snprintf(display, sizeof(display), "%s", peers[idx].name);
                    } else {
                        snprintf(display, sizeof(display), "%s", onion);
                    }
                    pthread_mutex_unlock(&peers_mutex);

                    char reply[ONION_LEN + NAME_LEN + 32];
                    snprintf(reply, sizeof(reply), "HANDSHAKE_COMPLETE:%s:%s", onion, display);
                    ws_reply(reply);
                    process_send_queue(onion);
                } else {
                    ws_reply("ERROR:failed to derive key");
                }
            } else {
                ws_reply("ERROR:no session for peer");
            }

        } else if (strncmp(msg, "REJECT:", 7) == 0) {
            char onion[ONION_LEN] = {0};
            snprintf(onion, sizeof(onion), "%s", msg + 7);

            remove_session(onion);

            RejectArgs *r_args = malloc(sizeof(RejectArgs));
            if (r_args) {
                snprintf(r_args->onion, sizeof(r_args->onion), "%s", onion);
                pthread_t thread;
                if (pthread_create(&thread, NULL, reject_thread, r_args) == 0) {
                    pthread_detach(thread);
                } else {
                    free(r_args);
                }
            }

            char reply[ONION_LEN + 20];
            snprintf(reply, sizeof(reply), "REJECTED:%s", onion);
            ws_reply(reply);

        } else if (strncmp(msg, "SAVE:", 5) == 0) {
            char *sep = strchr(msg + 5, ':');

            if (!sep) {
                ws_reply("ERROR:bad SAVE format");
            } else {
                char name[NAME_LEN] = {0};
                char onion[ONION_LEN] = {0};

                size_t nlen = (size_t)(sep - (msg + 5));
                size_t olen = strlen(sep + 1);

                if (nlen == 0 || nlen >= NAME_LEN ||
                    olen == 0 || olen >= ONION_LEN) {

                    ws_reply("ERROR:contact is empty or too long");
                } else {
                    memcpy(name, msg + 5, nlen);
                    memcpy(onion, sep + 1, olen);

                    if (!contact_field_is_valid(name) ||
                        !contact_field_is_valid(onion)) {

                        ws_reply("ERROR:invalid contact characters");
                    } else {
                        char pk_hex_temp[SP_PUBKEY_LEN * 2 + 1] = {0};
                        pthread_mutex_lock(&sessions_mutex);
                        SecureSession *sess = find_session_locked(onion);
                        if (sess && sess->handshake_done) {
                            bytes_to_hex(sess->peer_pk, SP_PUBKEY_LEN, pk_hex_temp);
                        }
                        pthread_mutex_unlock(&sessions_mutex);

                        pthread_mutex_lock(&peers_mutex);
                        int index = find_peer_index(onion);

                        if (index < 0 && peer_count >= MAX_PEERS) {
                            pthread_mutex_unlock(&peers_mutex);
                            ws_reply("ERROR:contact list is full");
                        } else {
                            if (index < 0)
                                index = peer_count++;

                            snprintf(peers[index].name, NAME_LEN, "%s", name);
                            snprintf(peers[index].onion, ONION_LEN, "%s", onion);
                            snprintf(peers[index].peer_pk_hex, sizeof(peers[index].peer_pk_hex), "%s", pk_hex_temp);

                            int save_ok = (save_peers() == 0);
                            pthread_mutex_unlock(&peers_mutex);

                            if (save_ok)
                                ws_reply("SAVED:ok");
                            else
                                ws_reply("ERROR:could not persist contact");
                        }
                    }
                }
            }
        
        } else if (strncmp(msg, "DELETE:", 7) == 0) {
            char onion[ONION_LEN] = {0};
            snprintf(onion, sizeof(onion), "%s", msg + 7);

            if (strlen(onion) == 0 || strlen(onion) >= ONION_LEN) {
                ws_reply("ERROR:bad DELETE format");
            } else {
                pthread_mutex_lock(&peers_mutex);
                int index = find_peer_index(onion);
                if (index < 0) {
                    pthread_mutex_unlock(&peers_mutex);
                    ws_reply("ERROR:contact not found");
                } else {
                    for (int i = index; i < peer_count - 1; i++) {
                        peers[i] = peers[i + 1];
                    }
                    peer_count--;

                    int save_ok = (save_peers() == 0);
                    pthread_mutex_unlock(&peers_mutex);

                    if (save_ok) {
                        char log_path[512];
                        snprintf(log_path, sizeof(log_path), "/data/%s.log", onion);
                        unlink(log_path);

                        char reply[ONION_LEN + 16];
                        snprintf(reply, sizeof(reply), "DELETED:%s", onion);
                        ws_reply(reply);
                    } else {
                        ws_reply("ERROR:could not persist contact delete");
                    }
                }
            }

        } else if (strncmp(msg, "SEND:", 5) == 0) {
            char *sep = strchr(msg + 5, ':');
            if (sep) {
                char onion[ONION_LEN];
                size_t olen = sep - (msg + 5);
                if (olen >= ONION_LEN) olen = ONION_LEN - 1;
                memcpy(onion, msg + 5, olen);
                onion[olen] = '\0';
                
                const char *text = sep + 1;
                append_to_queue(onion, text);
                
                int needs_handshake = 0;
                SecureSession *sess = get_or_create_session(onion);
                pthread_mutex_lock(&sessions_mutex);
                if (sess && !sess->handshake_done && !sess->handshake_in_progress) {
                    needs_handshake = 1;
                    sess->handshake_in_progress = 1;
                } else if (sess && !sess->handshake_done && sess->handshake_in_progress) {
                    // Already in progress, just queue
                    needs_handshake = 0;
                }
                pthread_mutex_unlock(&sessions_mutex);

                if (needs_handshake) {
                    DialArgs *args = malloc(sizeof(DialArgs));
                    if (args) {
                        snprintf(args->onion, sizeof(args->onion), "%s", onion);
                        pthread_t thread;
                        if (pthread_create(&thread, NULL, dial_thread, args) == 0) {
                            pthread_detach(thread);
                        } else {
                            free(args);
                            pthread_mutex_lock(&sessions_mutex);
                            if (sess) sess->handshake_in_progress = 0;
                            pthread_mutex_unlock(&sessions_mutex);
                        }
                    } else {
                        pthread_mutex_lock(&sessions_mutex);
                        if (sess) sess->handshake_in_progress = 0;
                        pthread_mutex_unlock(&sessions_mutex);
                    }
                } else if (sess && sess->handshake_done) {
                    process_send_queue(onion);
                }

            } else {
                ws_reply("ERROR:bad SEND format");
            }

        } else if (strncmp(msg, "HISTORY:", 8) == 0) {
            char onion[ONION_LEN];
            snprintf(onion, sizeof(onion), "%s", msg + 8);
            char path[512];
            snprintf(path, sizeof(path), "/data/%s.log", onion);
            FILE *f = fopen(path, "r");
            if (f) {
                char line[MAX_PAYLOAD + 256];
                while (fgets(line, sizeof(line), f)) {
                    size_t ln = strlen(line);
                    if (ln > 0 && line[ln-1] == '\n') line[ln-1] = '\0';
                    queue_push(line);
                }
                fclose(f);
                lws_callback_on_writable(wsi);
            }

        } else if (strcmp(msg, "LIST") == 0) {
            char out[MAX_PAYLOAD];
            pthread_mutex_lock(&peers_mutex);
            build_peers_json(out, sizeof(out));
            pthread_mutex_unlock(&peers_mutex);
            ws_reply(out);

        } else if (strncmp(msg, "CHECK_ONLINE:", 13) == 0) {
            CheckOnlineArgs *args = malloc(sizeof(CheckOnlineArgs));
            if (args) {
                size_t olen = len - 13;
                if (olen >= sizeof(args->onion)) olen = sizeof(args->onion) - 1;
                memcpy(args->onion, msg + 13, olen);
                args->onion[olen] = '\0';

                pthread_t thread;
                if (pthread_create(&thread, NULL, check_online_thread, args) == 0) {
                    pthread_detach(thread);
                } else {
                    free(args);
                }
            }

        } else if (strncmp(msg, "GROUP_CREATE:", 13) == 0) {
            char name[NAME_LEN];
            snprintf(name, sizeof(name), "%s", msg + 13);
            int idx = create_group(name);
            if (idx >= 0) {
                char reply[512];
                pthread_mutex_lock(&groups_mutex);
                snprintf(reply, sizeof(reply), "GROUP_CREATED:%s:%s", groups[idx].group_id, groups[idx].name);
                pthread_mutex_unlock(&groups_mutex);
                ws_reply(reply);
            } else {
                ws_reply("ERROR:failed to create group");
            }
        } else if (strncmp(msg, "GROUP_ADD_MEMBER:", 17) == 0) {
            char *sep = strchr(msg + 17, ':');
            if (sep) {
                char group_id[33] = {0};
                char onion[ONION_LEN] = {0};
                size_t id_len = sep - (msg + 17);
                if (id_len >= sizeof(group_id)) id_len = sizeof(group_id) - 1;
                memcpy(group_id, msg + 17, id_len);
                snprintf(onion, sizeof(onion), "%s", sep + 1);
                
                int res = add_member_and_distribute(group_id, onion);
                if (res > 0) {
                    ws_reply("GROUP_MEMBER_ADDED:ok");
                } else {
                    ws_reply("ERROR:failed to add member");
                }
            } else {
                ws_reply("ERROR:bad GROUP_ADD_MEMBER format");
            }
        } else if (strncmp(msg, "GROUP_SEND:", 11) == 0) {
            char *sep = strchr(msg + 11, ':');
            if (sep) {
                char group_id[33] = {0};
                size_t id_len = sep - (msg + 11);
                if (id_len >= sizeof(group_id)) id_len = sizeof(group_id) - 1;
                memcpy(group_id, msg + 11, id_len);
                const char *text = sep + 1;
                
                process_group_send_queue(group_id, text);
            } else {
                ws_reply("ERROR:bad GROUP_SEND format");
            }
        } else if (strncmp(msg, "GROUP_LEAVE:", 12) == 0) {
            char group_id[33] = {0};
            snprintf(group_id, sizeof(group_id), "%s", msg + 12);
            leave_group_async(group_id);
        } else if (strncmp(msg, "GROUP_KICK:", 11) == 0) {
            char *sep = strchr(msg + 11, ':');
            if (sep) {
                char group_id[33] = {0};
                char onion[ONION_LEN] = {0};
                size_t id_len = sep - (msg + 11);
                if (id_len >= sizeof(group_id)) id_len = sizeof(group_id) - 1;
                memcpy(group_id, msg + 11, id_len);
                snprintf(onion, sizeof(onion), "%s", sep + 1);
                
                kick_member_async(group_id, onion);
            } else {
                ws_reply("ERROR:bad GROUP_KICK format");
            }
        } else if (strcmp(msg, "LIST_GROUPS") == 0) {
            char out[MAX_PAYLOAD];
            pthread_mutex_lock(&groups_mutex);
            int pos = snprintf(out, sizeof(out), "GROUPS:[");
            for (int i = 0; i < group_count; i++) {
                if (pos < sizeof(out) - 2) {
                    pos += snprintf(out + pos, sizeof(out) - pos, "%s{\"id\":\"%s\",\"name\":\"%s\",\"admin\":\"%s\",\"member_count\":%d,\"members\":[",
                        (i > 0 ? "," : ""), groups[i].group_id, groups[i].name, groups[i].admin_onion, groups[i].member_count);
                    for (int j = 0; j < groups[i].member_count; j++) {
                        pos += snprintf(out + pos, sizeof(out) - pos, "%s\"%s\"", (j > 0 ? "," : ""), groups[i].member_onions[j]);
                    }
                    pos += snprintf(out + pos, sizeof(out) - pos, "]}");
                }
            }
            if (pos < sizeof(out) - 2) snprintf(out + pos, sizeof(out) - pos, "]");
            pthread_mutex_unlock(&groups_mutex);
            ws_reply(out);
        } else {
            char echo[MAX_PAYLOAD];
            size_t clen = len < MAX_PAYLOAD - 1 ? len : MAX_PAYLOAD - 1;
            memcpy(echo, in, clen);
            echo[clen] = '\0';
            ws_reply(echo);
        }

        lws_callback_on_writable(wsi);
        break;
    }

    case LWS_CALLBACK_SERVER_WRITEABLE: {
        char q_msg[MAX_PAYLOAD];
        if (queue_pop(q_msg, sizeof(q_msg))) {
            unsigned char buf[LWS_PRE + MAX_PAYLOAD];
            size_t q_len = strlen(q_msg);
            memcpy(&buf[LWS_PRE], q_msg, q_len);
            lws_write(wsi, &buf[LWS_PRE], q_len, LWS_WRITE_TEXT);
            lws_callback_on_writable(wsi);
        }
        break;
    }

    default:
        break;
    }
    return 0;
}

struct lws_protocols protocols[] = {
    { "http", callback_http, 0, 0,           0, NULL, 0 },
    { "chat", callback_ws,   0, MAX_PAYLOAD, 0, NULL, 0 },
    { NULL,   NULL,          0, 0,           0, NULL, 0 }
};
