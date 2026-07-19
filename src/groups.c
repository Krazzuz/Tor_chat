#include "groups.h"
#include "utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>

Group groups[MAX_GROUPS];
int group_count = 0;
pthread_mutex_t groups_mutex = PTHREAD_MUTEX_INITIALIZER;

static void ensure_groups_dir() {
    struct stat st = {0};
    if (stat(GROUPS_DIR, &st) == -1) {
        mkdir(GROUPS_DIR, 0700);
    }
}

int create_group(const char *name) {
    pthread_mutex_lock(&groups_mutex);
    if (group_count >= MAX_GROUPS) {
        pthread_mutex_unlock(&groups_mutex);
        return -1;
    }
    
    Group *g = &groups[group_count];
    memset(g, 0, sizeof(Group));
    
    uint8_t raw_id[16];
    randombytes_buf(raw_id, sizeof(raw_id));
    bytes_to_hex(raw_id, sizeof(raw_id), g->group_id);
    
    strncpy(g->name, name, NAME_LEN - 1);
    g->name[NAME_LEN - 1] = '\0';
    g->member_count = 0;
    randombytes_buf(g->group_key, SP_GROUP_KEY_LEN);
    g->epoch = 1;
    g->is_admin = 1;

    // admin_onion is our_onion
    extern char our_onion[];
    strncpy(g->admin_onion, our_onion, ONION_LEN - 1);
    g->admin_onion[ONION_LEN - 1] = '\0';
    
    add_member_locked(g, our_onion);
    
    group_count++;
    pthread_mutex_unlock(&groups_mutex);
    
    save_group(g);
    return group_count - 1;
}

int find_group(const char *group_id) {
    for (int i = 0; i < group_count; i++) {
        if (strcmp(groups[i].group_id, group_id) == 0) {
            return i;
        }
    }
    return -1;
}

int add_member_locked(Group *g, const char *onion) {
    if (g->member_count >= MAX_PEERS) return -1;
    for (int i = 0; i < g->member_count; i++) {
        if (strcmp(g->member_onions[i], onion) == 0) {
            return 0; // Already a member
        }
    }
    strncpy(g->member_onions[g->member_count], onion, ONION_LEN - 1);
    g->member_onions[g->member_count][ONION_LEN - 1] = '\0';
    g->member_count++;
    return 1;
}

int remove_member_locked(Group *g, const char *onion) {
    for (int i = 0; i < g->member_count; i++) {
        if (strcmp(g->member_onions[i], onion) == 0) {
            // Shift remaining elements
            for (int j = i; j < g->member_count - 1; j++) {
                strncpy(g->member_onions[j], g->member_onions[j + 1], ONION_LEN);
            }
            g->member_count--;
            return 1; // Removed
        }
    }
    return 0; // Not found
}

#include "network_threads.h"

int add_member_and_distribute(const char *group_id, const char *onion) {
    pthread_mutex_lock(&groups_mutex);
    int g_idx = find_group(group_id);
    if (g_idx < 0) {
        pthread_mutex_unlock(&groups_mutex);
        return -1;
    }
    Group *g = &groups[g_idx];
    if (!g->is_admin) {
        pthread_mutex_unlock(&groups_mutex);
        return -1;
    }
    int res = add_member_locked(g, onion);
    if (res == 1) {
        save_group(g);
        pthread_mutex_unlock(&groups_mutex);
        distribute_group_key_async(group_id, onion);
        return 1;
    }
    pthread_mutex_unlock(&groups_mutex);
    return res;
}

int save_group(const Group *g) {
    ensure_groups_dir();
    char tmp_path[512];
    char final_path[512];
    snprintf(final_path, sizeof(final_path), "%s/%s.meta", GROUPS_DIR, g->group_id);
    snprintf(tmp_path, sizeof(tmp_path), "%s.tmp", final_path);
    
    FILE *f = fopen(tmp_path, "w");
    if (!f) return -1;
    
    char key_hex[SP_GROUP_KEY_LEN * 2 + 1];
    bytes_to_hex(g->group_key, SP_GROUP_KEY_LEN, key_hex);
    
    fprintf(f, "%s\t%s\t%u\t%d\t%s\t%s\n", g->group_id, g->name, g->epoch, g->is_admin, key_hex, g->admin_onion);
    for (int i = 0; i < g->member_count; i++) {
        fprintf(f, "MEMBER\t%s\n", g->member_onions[i]);
    }
    
    fclose(f);
    rename(tmp_path, final_path);
    return 0;
}

void load_groups(void) {
    ensure_groups_dir();
    DIR *d = opendir(GROUPS_DIR);
    if (!d) return;
    
    group_count = 0;
    struct dirent *dir;
    while ((dir = readdir(d)) != NULL && group_count < MAX_GROUPS) {
        if (strstr(dir->d_name, ".meta")) {
            char path[512];
            snprintf(path, sizeof(path), "%s/%s", GROUPS_DIR, dir->d_name);
            FILE *f = fopen(path, "r");
            if (f) {
                char line[1024];
                if (fgets(line, sizeof(line), f)) {
                    line[strcspn(line, "\r\n")] = '\0';
                    Group *g = &groups[group_count];
                    memset(g, 0, sizeof(Group));
                    
                    char key_hex[SP_GROUP_KEY_LEN * 2 + 1];
                    if (sscanf(line, "%32s\t%63[^\t]\t%u\t%d\t%64s\t%255[^\n]", g->group_id, g->name, &g->epoch, &g->is_admin, key_hex, g->admin_onion) >= 5) {
                        hex_to_bytes(key_hex, g->group_key, SP_GROUP_KEY_LEN);
                        while (fgets(line, sizeof(line), f)) {
                            line[strcspn(line, "\r\n")] = '\0';
                            if (strncmp(line, "MEMBER\t", 7) == 0) {
                                char *onion = line + 7;
                                add_member_locked(g, onion);
                            }
                        }
                        group_count++;
                    }
                }
                fclose(f);
            }
        }
    }
    closedir(d);
}

int group_msg_is_new(Group *g, const char *msg_id) {
    for (int i = 0; i < MAX_SEEN_MSGS; i++) {
        if (g->seen_msgs[i][0] != '\0' && strcmp(g->seen_msgs[i], msg_id) == 0) {
            return 0; // Not new
        }
    }
    strncpy(g->seen_msgs[g->seen_msg_idx], msg_id, 16);
    g->seen_msgs[g->seen_msg_idx][16] = '\0';
    g->seen_msg_idx = (g->seen_msg_idx + 1) % MAX_SEEN_MSGS;
    return 1; // New
}
