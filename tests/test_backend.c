#include <stdio.h>
#include <assert.h>
#include <string.h>
#include <sodium.h>

// Forward declarations to avoid missing headers if necessary, though file_sharing_real.c includes them
#include "../src/Securityprovider.h"

// We will compile this file by itself, so we include the C files to test their internals.
#include "../src/Securityprovider.c"

// Provide mocks for external dependencies of file_sharing_real.c
struct lws_context;
void lws_cancel_service(struct lws_context *context) {}
char our_onion[256];

int encrypt_file_payload(const char *recipient, const unsigned char *plain, size_t plain_len, unsigned char *out_cipher) { return -1; }
int decrypt_file_payload(const char *sender, const unsigned char *cipher, size_t cipher_len, unsigned char *out_plain) { return -1; }
int tor_connect(const char *onion_host, int dest_port) { return -1; }
int tor_connect_no_clear(const char *onion_host, int dest_port) { return -1; }
void tor_clear_cache(void) {}
void distribute_group_key_async(const char *group_id, const char *member_onion) {}
void re_flood_group_msg_async(const char *group_id, const char *sender_onion, uint32_t epoch, const char *msg_id, const char *cipher_hex) {}
void leave_group_async(const char *group_id) {}
void kick_member_async(const char *group_id, const char *target_onion) {}

#include "../src/file_sharing.c"
#include "../src/utils.c"
#undef GROUPS_DIR
#define GROUPS_DIR "/tmp/groups_test"
#include "../src/groups.c"
void test_keygen_and_derive() {
    uint8_t pk1[SP_PUBKEY_LEN], sk1[SP_SECKEY_LEN];
    uint8_t pk2[SP_PUBKEY_LEN], sk2[SP_SECKEY_LEN];

    sp_keygen(pk1, sk1);
    sp_keygen(pk2, sk2);

    SecuritySession sess1 = {0};
    SecuritySession sess2 = {0};

    int r1 = sp_derive(pk2, sk1, &sess1);
    int r2 = sp_derive(pk1, sk2, &sess2);

    assert(r1 == 0);
    assert(r2 == 0);
    assert(sess1.ready == 1);
    assert(sess2.ready == 1);
    assert(memcmp(sess1.shared, sess2.shared, sizeof(sess1.shared)) == 0);
    printf("test_keygen_and_derive passed\n");
}

void test_encrypt_decrypt() {
    uint8_t pk1[SP_PUBKEY_LEN], sk1[SP_SECKEY_LEN];
    uint8_t pk2[SP_PUBKEY_LEN], sk2[SP_SECKEY_LEN];
    sp_keygen(pk1, sk1);
    sp_keygen(pk2, sk2);
    
    SecuritySession sess1 = {0};
    SecuritySession sess2 = {0};
    sp_derive(pk2, sk1, &sess1);
    sp_derive(pk1, sk2, &sess2);

    const char *msg = "Hello secure world!";
    uint8_t cipher[1024];
    int cipher_len = sp_encrypt(&sess1, (const uint8_t*)msg, strlen(msg)+1, cipher);
    assert(cipher_len > 0);

    uint8_t plain[1024];
    int plain_len = sp_decrypt(&sess2, cipher, cipher_len, plain);
    assert(plain_len == strlen(msg)+1);
    assert(strcmp((char*)plain, msg) == 0);
    printf("test_encrypt_decrypt passed\n");
}

void test_sanitize_filename() {
    char out[256];
    sanitize_filename("valid_name.txt", out, sizeof(out));
    assert(strcmp(out, "valid_name.txt") == 0);

    sanitize_filename("../hidden/file.txt", out, sizeof(out));
    assert(strcmp(out, "hiddenfile.txt") == 0);
    
    sanitize_filename("C:\\Windows\\system32\\cmd.exe", out, sizeof(out));
    assert(strcmp(out, "CWindowssystem32cmd.exe") == 0);
    
    printf("test_sanitize_filename passed\n");
}

void test_b64_decode() {
    const char *b64 = "SGVsbG8=";
    unsigned char out[256];
    size_t len = b64_decode(b64, strlen(b64), out);
    assert(len == 5);
    out[len] = '\0';
    assert(strcmp((char*)out, "Hello") == 0);
    printf("test_b64_decode passed\n");
}

void test_group_symmetric_encrypt_decrypt() {
    uint8_t key[SP_GROUP_KEY_LEN];
    randombytes_buf(key, sizeof(key));

    const char *msg = "Group message test!";
    uint8_t cipher[1024];
    int cipher_len = sp_encrypt_symmetric(key, (const uint8_t*)msg, strlen(msg)+1, cipher);
    assert(cipher_len > 0);

    uint8_t plain[1024];
    int plain_len = sp_decrypt_symmetric(key, cipher, cipher_len, plain);
    assert(plain_len == strlen(msg)+1);
    assert(strcmp((char*)plain, msg) == 0);
    printf("test_group_symmetric_encrypt_decrypt passed\n");
}

void test_groups() {
    create_group("Secret Lair");
    assert(group_count == 1);
    
    int g_idx = 0;
    Group *g = &groups[g_idx];
    assert(strcmp(g->name, "Secret Lair") == 0);
    assert(g->is_admin == 1);
    
    add_member_locked(g, "some_onion_address_123");
    save_group(g);
    
    memset(groups, 0, sizeof(groups));
    group_count = 0;
    
    load_groups();
    assert(group_count == 1);
    Group *g2 = &groups[0];
    assert(strcmp(g2->name, "Secret Lair") == 0);
    assert(g2->is_admin == 1);
    assert(g2->member_count == 2);
    assert(strcmp(g2->member_onions[1], "some_onion_address_123") == 0);
    
    printf("test_groups passed\n");
}

int main() {
    if (sodium_init() < 0) {
        printf("Failed to initialize sodium\n");
        return 1;
    }
    test_keygen_and_derive();
    test_encrypt_decrypt();
    test_group_symmetric_encrypt_decrypt();
    test_sanitize_filename();
    test_b64_decode();
    test_groups();
    printf("All backend tests passed!\n");
    return 0;
}
