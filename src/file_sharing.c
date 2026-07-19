#include "file_sharing.h"
#include "tor_socks.h"
#include <libwebsockets.h>
#include <string.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <pthread.h>
#include <unistd.h>
#include <sys/socket.h>
#include "groups.h"

#define FS_ONION_LEN 256

static struct lws_context *fs_ctx = NULL;
static fs_push_text_fn fs_push_text = NULL;

static char fs_accum[FILE_PAYLOAD];
static size_t fs_accum_len = 0;
static size_t fs_accum_target = 0;
static char fs_recipient[FS_ONION_LEN];
static char fs_filename[256];
static char our_onion_copy[FS_ONION_LEN];

static const int b64index[256] = {
    0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
    0,0,0,0,0,0,0,0,0,0,0,62,63,62,62,63,52,53,54,55,56,57,58,59,60,61,0,0,0,0,0,0,
    0,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,0,0,0,0,63,
    0,26,27,28,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43,44,45,46,47,48,49,50,51
};

static size_t b64_decode(const char *in, size_t in_len, unsigned char *out) {
    size_t out_len = 0;
    int v = 0, val = 0;
    for (size_t i = 0; i < in_len; i++) {
        unsigned char c = in[i];
        if (c == '=') break;
        if (c > 127) continue;
        int idx = b64index[c];
        if (idx == 0 && c != 'A') continue; // Invalid chars ignored
        val = (val << 6) | idx;
        v += 6;
        if (v >= 8) {
            out[out_len++] = (val >> (v - 8)) & 0xFF;
            v -= 8;
        }
    }
    return out_len;
}

void file_share_init(struct lws_context *context, fs_push_text_fn push_text) {
    fs_ctx = context;
    fs_push_text = push_text;
}

static void *file_send_thread(void *arg) {
    (void)arg;
    printf("file_send_thread: connecting to %s\n", fs_recipient);
    fflush(stdout);
    
    pthread_mutex_lock(&groups_mutex);
    int g_idx = find_group(fs_recipient);
    if (g_idx >= 0) {
        Group g = groups[g_idx];
        pthread_mutex_unlock(&groups_mutex);
        
        int success_count = 0;
        for (int i = 0; i < g.member_count; i++) {
            if (strcmp(g.member_onions[i], our_onion_copy) == 0) continue;
            
            unsigned char *cipher_buf = malloc(fs_accum_len + 40);
            int cipher_len = -1;
            if (cipher_buf) {
                cipher_len = encrypt_file_payload(g.member_onions[i], (const unsigned char *)fs_accum, fs_accum_len, cipher_buf);
            }
            
            if (cipher_len >= 0) {
                int fd = tor_connect(g.member_onions[i], 9001);
                if (fd >= 0) {
                    char header[512];
                    int hlen = snprintf(header, sizeof(header), "FILE_ENC:%s:%s:%d:", our_onion_copy, fs_filename, cipher_len);
                    send(fd, header, hlen, 0);
                    
                    size_t sent = 0;
                    size_t total_len = (size_t)cipher_len;
                    while (sent < total_len) {
                        ssize_t s = send(fd, cipher_buf + sent, total_len - sent, 0);
                        if (s <= 0) break;
                        sent += s;
                    }
                    close(fd);
                    success_count++;
                }
            }
            if (cipher_buf) free(cipher_buf);
        }
        
        if (success_count > 0) {
            if (fs_push_text) fs_push_text("SENT_FILE:ok");
            char path[512];
            snprintf(path, sizeof(path), "/data/%s.log", fs_recipient);
            FILE *lf = fopen(path, "a");
            if (lf) {
                fprintf(lf, "HISTORY_SENT_FILE:You:%s:%zu\n", fs_filename, fs_accum_len);
                fclose(lf);
            }
        } else {
            if (fs_push_text) fs_push_text("ERROR:file send failed to group");
        }
        
        if (fs_ctx) lws_cancel_service(fs_ctx);
        return NULL;
    }
    pthread_mutex_unlock(&groups_mutex);
    
    // Try encrypting first
    unsigned char *cipher_buf = malloc(fs_accum_len + 40); // nonce(24) + mac(16)
    int cipher_len = -1;
    if (cipher_buf) {
        cipher_len = encrypt_file_payload(fs_recipient, (const unsigned char *)fs_accum, fs_accum_len, cipher_buf);
    }
    
    if (cipher_len < 0) {
        printf("file_send_thread: encryption required but session not secure\n");
        fflush(stdout);
        if (fs_push_text) fs_push_text("ERROR:file send failed (encryption required)");
        if (cipher_buf) free(cipher_buf);
        if (fs_ctx) lws_cancel_service(fs_ctx);
        return NULL;
    }
    
    int fd = tor_connect(fs_recipient, 9001);
    if (fd < 0) {
        if (fs_push_text) fs_push_text("ERROR:file send failed");
        if (cipher_buf) free(cipher_buf);
    } else {
        char header[512];
        int hlen;
        hlen = snprintf(header, sizeof(header), "FILE_ENC:%s:%s:%d:", our_onion_copy, fs_filename, cipher_len);
        send(fd, header, hlen, 0);
        
        size_t sent = 0;
        const char *send_data = (const char *)cipher_buf;
        size_t total_len = (size_t)cipher_len;
        
        while (sent < total_len) {
            ssize_t s = send(fd, send_data + sent, total_len - sent, 0);
            if (s <= 0) break;
            sent += s;
        }
        close(fd);
        if (cipher_buf) free(cipher_buf);
        if (fs_push_text) fs_push_text("SENT_FILE:ok");
        char path[512];
        snprintf(path, sizeof(path), "/data/%s.log", fs_recipient);
        FILE *lf = fopen(path, "a");
        if (lf) {
            fprintf(lf, "HISTORY_SENT_FILE:You:%s:%zu\n", fs_filename, fs_accum_len);
            fclose(lf);
        }
    }
    if (fs_ctx) lws_cancel_service(fs_ctx);
    return NULL;
}

int file_share_ws_receive(const void *in, size_t len, struct lws *wsi, const char *our_onion, char *reply_out, size_t reply_out_len) {
    (void)wsi;
    const char *msg = (const char *)in;
    
    if (strncmp(msg, "FILE_START:", 11) == 0) {
        char *p1 = strchr(msg + 11, ':');
        if (!p1) return 0;
        char *p2 = strchr(p1 + 1, ':');
        if (!p2) return 0;
        
        size_t rlen = p1 - (msg + 11);
        if (rlen >= FS_ONION_LEN) return 0;
        strncpy(fs_recipient, msg + 11, rlen);
        fs_recipient[rlen] = '\0';
        
        size_t flen = p2 - (p1 + 1);
        if (flen >= 256) return 0;
        strncpy(fs_filename, p1 + 1, flen);
        fs_filename[flen] = '\0';
        
        fs_accum_target = strtoul(p2 + 1, NULL, 10);
        if (fs_accum_target > FILE_PAYLOAD) {
            snprintf(reply_out, reply_out_len, "ERROR:File exceeds payload limit");
            return 1;
        }
        fs_accum_len = 0;
        
        strncpy(our_onion_copy, our_onion, FS_ONION_LEN - 1);
        our_onion_copy[FS_ONION_LEN - 1] = '\0';
        
        snprintf(reply_out, reply_out_len, "FILE_START_ACK");
        return 1;
    }
    else if (strncmp(msg, "FILE_CHUNK:", 11) == 0) {
        char *p1 = strchr(msg + 11, ':');
        if (!p1) return 0;
        const char *b64 = p1 + 1;
        size_t b64_len = len - (b64 - msg);
        
        if (fs_accum_len + (b64_len * 3 / 4) >= FILE_PAYLOAD) {
            snprintf(reply_out, reply_out_len, "ERROR:File chunk exceeds payload limit");
            return 1;
        }
        
        size_t decoded_len = b64_decode(b64, b64_len, (unsigned char*)fs_accum + fs_accum_len);
        fs_accum_len += decoded_len;
        
        snprintf(reply_out, reply_out_len, "FILE_CHUNK_ACK:%.*s", (int)(p1 - (msg + 11)), msg + 11);
        return 1;
    }
    else if (strcmp(msg, "FILE_END") == 0) {
        pthread_t th;
        pthread_create(&th, NULL, file_send_thread, NULL);
        pthread_detach(th);
        
        reply_out[0] = '\0';
        return 1;
    }
    return 0;
}

static void sanitize_filename(const char *in, char *out, size_t max) {
    size_t j = 0;
    for (size_t i = 0; in[i] && j < max - 1; i++) {
        if (in[i] == '/' || in[i] == '\\' || in[i] == ':') continue;
        if (in[i] == '.' && in[i+1] == '.') { i++; continue; } 
        out[j++] = in[i];
    }
    out[j] = '\0';
}

void file_share_handle_p2p(int peer_fd, const char *initial_buf, size_t initial_len, const char *display) {
    int is_encrypted = (strncmp(initial_buf, "FILE_ENC:", 9) == 0);
    const char *header_start = is_encrypted ? initial_buf + 9 : initial_buf + 5;
    const char *p1 = strchr(header_start, ':');
    if (!p1) return;
    const char *p2 = strchr(p1 + 1, ':');
    if (!p2) return;
    const char *p3 = strchr(p2 + 1, ':');
    if (!p3) return;
    
    char sender[FS_ONION_LEN] = {0};
    strncpy(sender, header_start, p1 - header_start);
    
    char filename[256] = {0};
    strncpy(filename, p1 + 1, p2 - (p1 + 1));
    char clean_filename[256];
    sanitize_filename(filename, clean_filename, sizeof(clean_filename));
    
    size_t file_size = strtoul(p2 + 1, NULL, 10);
    
    char filepath[512];
    snprintf(filepath, sizeof(filepath), "/data/%s", clean_filename);
    printf("file_share_handle_p2p: receiving file %s to %s (encrypted: %d)\n", clean_filename, filepath, is_encrypted);
    fflush(stdout);
    
    if (is_encrypted) {
        unsigned char *cipher_buf = malloc(file_size);
        if (!cipher_buf) {
            printf("file_share_handle_p2p: out of memory for cipher buffer\n");
            return;
        }
        
        const char *data_start = p3 + 1;
        size_t data_len = initial_len - (data_start - initial_buf);
        if (data_len > 0) {
            memcpy(cipher_buf, data_start, data_len);
        }
        
        size_t total_read = data_len;
        while (total_read < file_size) {
            ssize_t n = recv(peer_fd, (char *)cipher_buf + total_read, file_size - total_read, 0);
            if (n <= 0) break;
            total_read += n;
        }
        
        unsigned char *plain_buf = malloc(total_read);
        int plain_len = -1;
        if (plain_buf) {
            plain_len = decrypt_file_payload(sender, cipher_buf, total_read, plain_buf);
        }
        
        if (plain_len >= 0) {
            FILE *f = fopen(filepath, "wb");
            if (f) {
                fwrite(plain_buf, 1, plain_len, f);
                fclose(f);
                
                char notify[1024];
                snprintf(notify, sizeof(notify), "RECV_FILE:%s:%s:%d", display ? display : sender, clean_filename, plain_len);
                if (fs_push_text) fs_push_text(notify);
                char path[512];
                snprintf(path, sizeof(path), "/data/%s.log", sender);
                FILE *lf = fopen(path, "a");
                if (lf) {
                    fprintf(lf, "HISTORY_RECV_FILE:%s:%s:%d\n", display ? display : sender, clean_filename, plain_len);
                    fclose(lf);
                }
                if (fs_ctx) lws_cancel_service(fs_ctx);
            } else {
                printf("file_share_handle_p2p: could not open file %s for writing\n", filepath);
            }
        } else {
            printf("file_share_handle_p2p: decryption failed for file\n");
        }
        
        if (cipher_buf) free(cipher_buf);
        if (plain_buf) free(plain_buf);
    } else {
        printf("file_share_handle_p2p: rejected unencrypted file from %s\n", display ? display : sender);
        fflush(stdout);
    }
}

int file_share_queue_pop(char **out, size_t *out_len) { return 0; }
int file_share_queue_has_items(void) { return 0; }
