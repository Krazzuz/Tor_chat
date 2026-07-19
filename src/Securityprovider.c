#include "Securityprovider.h"
#include <string.h>

void sp_keygen(uint8_t pk[SP_PUBKEY_LEN], uint8_t sk[SP_SECKEY_LEN])
{
    crypto_box_keypair(pk, sk);
}

int sp_derive(const uint8_t peer_pk[SP_PUBKEY_LEN],
              const uint8_t my_sk[SP_SECKEY_LEN],
              SecuritySession *sess)
{
    if (crypto_box_beforenm(sess->shared, peer_pk, my_sk) != 0)
        return -1;
    sess->ready = 1;
    return 0;
}

int sp_encrypt(const SecuritySession *sess,
               const uint8_t *plain, size_t plain_len,
               uint8_t *out_buf)
{
    if (!sess->ready) return -1;

    uint8_t *nonce      = out_buf;
    uint8_t *ciphertext = out_buf + SP_NONCE_LEN;

    randombytes_buf(nonce, SP_NONCE_LEN);

    if (crypto_box_easy_afternm(ciphertext, plain, plain_len, nonce, sess->shared) != 0)
        return -1;

    return (int)(SP_NONCE_LEN + SP_MAC_LEN + plain_len);
}

int sp_decrypt(const SecuritySession *sess,
               const uint8_t *in_buf, size_t in_len,
               uint8_t *out_plain)
{
    if (!sess->ready) return -1;
    if (in_len <= SP_NONCE_LEN + SP_MAC_LEN) return -1;

    const uint8_t *nonce      = in_buf;
    const uint8_t *ciphertext = in_buf + SP_NONCE_LEN;
    size_t         ct_len     = in_len - SP_NONCE_LEN;

    if (crypto_box_open_easy_afternm(out_plain, ciphertext, ct_len, nonce, sess->shared) != 0)
        return -1;

    return (int)(ct_len - SP_MAC_LEN);
}

int sp_encrypt_symmetric(const uint8_t key[SP_GROUP_KEY_LEN],
                          const uint8_t *plain, size_t plain_len,
                          uint8_t *out_buf)
{
    uint8_t *nonce = out_buf;
    uint8_t *ciphertext = out_buf + SP_GROUP_NONCE_LEN;

    randombytes_buf(nonce, SP_GROUP_NONCE_LEN);

    if (crypto_secretbox_easy(ciphertext, plain, plain_len, nonce, key) != 0)
        return -1;

    return (int)(SP_GROUP_NONCE_LEN + SP_GROUP_MAC_LEN + plain_len);
}

int sp_decrypt_symmetric(const uint8_t key[SP_GROUP_KEY_LEN],
                          const uint8_t *in_buf, size_t in_len,
                          uint8_t *out_plain)
{
    if (in_len <= SP_GROUP_NONCE_LEN + SP_GROUP_MAC_LEN) return -1;

    const uint8_t *nonce = in_buf;
    const uint8_t *ciphertext = in_buf + SP_GROUP_NONCE_LEN;
    size_t ct_len = in_len - SP_GROUP_NONCE_LEN;

    if (crypto_secretbox_open_easy(out_plain, ciphertext, ct_len, nonce, key) != 0)
        return -1;

    return (int)(ct_len - SP_GROUP_MAC_LEN);
}