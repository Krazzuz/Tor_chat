#include "utils.h"
#include "config.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void bytes_to_hex(const uint8_t *src, size_t len, char *dst) {
    for (size_t i = 0; i < len; i++) {
        sprintf(dst + (i * 2), "%02x", src[i]);
    }
    dst[len * 2] = '\0';
}

int hex_to_bytes(const char *src, uint8_t *dst, size_t max_len) {
    size_t len = strlen(src);
    if (len % 2 != 0 || len / 2 > max_len) return -1;
    for (size_t i = 0; i < len / 2; i++) {
        unsigned int val;
        if (sscanf(src + (i * 2), "%02x", &val) != 1) return -1;
        dst[i] = (uint8_t)val;
    }
    return (int)(len / 2);
}

void append_to_log(const char *onion, const char *line) {
    char path[512];
    snprintf(path, sizeof(path), "/data/%s.log", onion);
    FILE *f = fopen(path, "a");
    if (f) {
        fprintf(f, "%s\n", line);
        fclose(f);
    }
}

void append_to_queue(const char *onion, const char *msg) {
    char path[512];
    snprintf(path, sizeof(path), "/data/%s.queue", onion);
    FILE *f = fopen(path, "a");
    if (f) {
        fprintf(f, "%s\n", msg);
        fclose(f);
    }
}

void remove_failed_from_log(const char *onion, const char *text) {
    char target_line[MAX_PAYLOAD + 50];
    snprintf(target_line, sizeof(target_line), "HISTORY_FAILED:You:%s", text);
    char path[512];
    snprintf(path, sizeof(path), "/data/%s.log", onion);
    FILE *f = fopen(path, "r");
    if (f) {
        char temp_path[512];
        snprintf(temp_path, sizeof(temp_path), "/data/%s.log.tmp", onion);
        FILE *ftmp = fopen(temp_path, "w");
        if (ftmp) {
            char line[MAX_PAYLOAD + 256];
            int removed = 0;
            while (fgets(line, sizeof(line), f)) {
                size_t ln = strlen(line);
                if (ln > 0 && line[ln-1] == '\n') line[ln-1] = '\0';
                if (!removed && strcmp(line, target_line) == 0) {
                    removed = 1;
                    continue;
                }
                fprintf(ftmp, "%s\n", line);
            }
            fclose(ftmp);
            fclose(f);
            rename(temp_path, path);
        } else {
            fclose(f);
        }
    }
}

void load_our_onion(void)
{
    if (getenv("MOCK_TOR") != NULL) {
        const char *mock_onion = getenv("MOCK_ONION");
        if (mock_onion) {
            snprintf(our_onion, sizeof(our_onion), "%s", mock_onion);
        } else {
            snprintf(our_onion, sizeof(our_onion), "mock_onion");
        }
        return;
    }
    FILE *f = fopen("tor_data/hidden_service/hostname", "r");
    if (!f) return;
    fgets(our_onion, sizeof(our_onion), f);
    fclose(f);
    size_t n = strlen(our_onion);
    if (n > 0 && our_onion[n - 1] == '\n') our_onion[n - 1] = '\0';
}
