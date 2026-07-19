#ifndef SECURITYPROVIDER_H
#define SECURITYPROVIDER_H

#include <sodium.h>
#include <stddef.h>
#include <stdint.h>

#define SP_PUBKEY_LEN  crypto_box_PUBLICKEYBYTES   
#define SP_SECKEY_LEN  crypto_box_SECRETKEYBYTES   
#define SP_NONCE_LEN   crypto_box_NONCEBYTES       
#define SP_MAC_LEN     crypto_box_MACBYTES         

#define SP_GROUP_KEY_LEN crypto_secretbox_KEYBYTES  // 32
#define SP_GROUP_NONCE_LEN crypto_secretbox_NONCEBYTES // 24
#define SP_GROUP_MAC_LEN crypto_secretbox_MACBYTES // 16

typedef struct {
    uint8_t shared[crypto_box_BEFORENMBYTES];  
    int     ready;
} SecuritySession;


void sp_keygen(uint8_t pk[SP_PUBKEY_LEN], uint8_t sk[SP_SECKEY_LEN]);


int  sp_derive(const uint8_t peer_pk[SP_PUBKEY_LEN],
               const uint8_t my_sk[SP_SECKEY_LEN],
               SecuritySession *sess);


int  sp_encrypt(const SecuritySession *sess,
                const uint8_t *plain, size_t plain_len,
                uint8_t *out_buf);


 
int  sp_decrypt(const SecuritySession *sess,
                const uint8_t *in_buf, size_t in_len,
                uint8_t *out_plain);

int sp_encrypt_symmetric(const uint8_t key[SP_GROUP_KEY_LEN],
                          const uint8_t *plain, size_t plain_len,
                          uint8_t *out_buf);

int sp_decrypt_symmetric(const uint8_t key[SP_GROUP_KEY_LEN],
                          const uint8_t *in_buf, size_t in_len,
                          uint8_t *out_plain);

#endif 