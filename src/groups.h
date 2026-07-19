#ifndef GROUPS_H
#define GROUPS_H

#include "config.h"
#include "Securityprovider.h"
#include <pthread.h>

#define MAX_SEEN_MSGS 500

typedef struct {
    char group_id[33];              
    char name[NAME_LEN];
    char member_onions[MAX_PEERS][ONION_LEN];
    int  member_count;
    uint8_t group_key[SP_GROUP_KEY_LEN];
    uint32_t epoch;
    int is_admin;                   
    char admin_onion[ONION_LEN];    
    char seen_msgs[MAX_SEEN_MSGS][17]; 
    int seen_msg_idx;
} Group;

extern Group groups[MAX_GROUPS];
extern int group_count;
extern pthread_mutex_t groups_mutex;

int create_group(const char *name);
int find_group(const char *group_id);
int add_member_locked(Group *g, const char *onion);
int remove_member_locked(Group *g, const char *onion);
int add_member_and_distribute(const char *group_id, const char *onion);
int save_group(const Group *g);
void load_groups(void);
int group_msg_is_new(Group *g, const char *msg_id);

#endif
