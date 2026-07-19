#ifndef NETWORK_THREADS_H
#define NETWORK_THREADS_H

#include "config.h"
#include "Securityprovider.h"

typedef struct {
    char onion[ONION_LEN];
} DialArgs;

typedef struct {
    char onion[ONION_LEN];
    char text[MAX_PAYLOAD];
    char our_onion[ONION_LEN];
} SendArgs;

typedef struct {
    char onion[ONION_LEN];
    char name[NAME_LEN];
    char eph_pk_hex[SP_PUBKEY_LEN * 2 + 1];
} AcceptArgs;

typedef struct {
    char onion[ONION_LEN];
} RejectArgs;

typedef struct {
    char onion[ONION_LEN];
} CheckOnlineArgs;

typedef struct {
    char group_id[ONION_LEN];
    char member_onion[ONION_LEN];
} DistributeGroupKeyArgs;

void process_send_queue(const char *onion);
void process_group_send_queue(const char *group_id, const char *text);

void distribute_group_key_async(const char *group_id, const char *member_onion);
void re_flood_group_msg_async(const char *group_id, const char *sender_onion, uint32_t epoch, const char *msg_id, const char *cipher_hex);
void leave_group_async(const char *group_id);
void kick_member_async(const char *group_id, const char *target_onion);


void *check_online_thread(void *arg);
void *dial_thread(void *arg);
void *accept_thread(void *arg);
void *reject_thread(void *arg);

#endif
