#ifndef SESSIONS_H
#define SESSIONS_H

#include "config.h"
#include "Securityprovider.h"
#include <pthread.h>

typedef struct {
    char onion[ONION_LEN];
    uint8_t peer_pk[SP_PUBKEY_LEN];
    SecuritySession sec_session;
    int handshake_done;
    int handshake_in_progress;
    uint8_t eph_sk[SP_SECKEY_LEN];
    uint8_t peer_eph_pk[SP_PUBKEY_LEN];
} SecureSession;

extern SecureSession sessions[MAX_PEERS];
extern int session_count;
extern pthread_mutex_t sessions_mutex;

extern uint8_t my_pk[SP_PUBKEY_LEN];
extern uint8_t my_sk[SP_SECKEY_LEN];

SecureSession *find_session_locked(const char *onion);
SecureSession *get_or_create_session(const char *onion);
void remove_session(const char *onion);

int encrypt_file_payload(const char *recipient, const unsigned char *plain, size_t plain_len, unsigned char *out_cipher);
int decrypt_file_payload(const char *sender, const unsigned char *cipher, size_t cipher_len, unsigned char *out_plain);

void load_or_generate_keys(void);

#endif
