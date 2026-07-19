#include "sessions.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

SecureSession sessions[MAX_PEERS];
int session_count = 0;
pthread_mutex_t sessions_mutex = PTHREAD_MUTEX_INITIALIZER;

uint8_t my_pk[SP_PUBKEY_LEN];
uint8_t my_sk[SP_SECKEY_LEN];

SecureSession *find_session_locked(const char *onion) {
    for (int i = 0; i < session_count; i++) {
        if (strcmp(sessions[i].onion, onion) == 0) {
            return &sessions[i];
        }
    }
    return NULL;
}

SecureSession *get_or_create_session(const char *onion) {
    pthread_mutex_lock(&sessions_mutex);
    SecureSession *sess = find_session_locked(onion);
    if (!sess) {
        if (session_count < MAX_PEERS) {
            sess = &sessions[session_count++];
            memset(sess, 0, sizeof(SecureSession));
            snprintf(sess->onion, sizeof(sess->onion), "%s", onion);
        }
    }
    pthread_mutex_unlock(&sessions_mutex);
    return sess;
}

void remove_session(const char *onion) {
    pthread_mutex_lock(&sessions_mutex);
    for (int i = 0; i < session_count; i++) {
        if (strcmp(sessions[i].onion, onion) == 0) {
            for (int j = i; j < session_count - 1; j++) {
                sessions[j] = sessions[j + 1];
            }
            session_count--;
            break;
        }
    }
    pthread_mutex_unlock(&sessions_mutex);
}

int encrypt_file_payload(const char *recipient, const unsigned char *plain, size_t plain_len, unsigned char *out_cipher) {
    int ret = -1;
    pthread_mutex_lock(&sessions_mutex);
    SecureSession *sess = find_session_locked(recipient);
    if (sess && sess->handshake_done) {
        ret = sp_encrypt(&sess->sec_session, plain, plain_len, out_cipher);
    }
    pthread_mutex_unlock(&sessions_mutex);
    return ret;
}

int decrypt_file_payload(const char *sender, const unsigned char *cipher, size_t cipher_len, unsigned char *out_plain) {
    int ret = -1;
    pthread_mutex_lock(&sessions_mutex);
    SecureSession *sess = find_session_locked(sender);
    if (sess && sess->handshake_done) {
        ret = sp_decrypt(&sess->sec_session, cipher, cipher_len, out_plain);
    }
    pthread_mutex_unlock(&sessions_mutex);
    return ret;
}

void load_or_generate_keys(void)
{
    FILE *f = fopen("/data/keys.bin", "rb");
    if (f) {
        size_t read_pk = fread(my_pk, 1, SP_PUBKEY_LEN, f);
        size_t read_sk = fread(my_sk, 1, SP_SECKEY_LEN, f);
        fclose(f);
        if (read_pk == SP_PUBKEY_LEN && read_sk == SP_SECKEY_LEN) {
            printf("Loaded handshake keypair from /data/keys.bin\n");
            fflush(stdout);
            return;
        }
    }

    // Generate new keypair
    sp_keygen(my_pk, my_sk);
    printf("Generated new handshake keypair\n");
    fflush(stdout);

    // Save to file
    f = fopen("/data/keys.bin", "wb");
    if (f) {
        fwrite(my_pk, 1, SP_PUBKEY_LEN, f);
        fwrite(my_sk, 1, SP_SECKEY_LEN, f);
        fclose(f);
        printf("Saved new handshake keypair to /data/keys.bin\n");
        fflush(stdout);
    } else {
        perror("Failed to save handshake keypair");
    }
}
