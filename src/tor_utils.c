#include "tor_utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int tor_started = 0;

int get_tor_bootstrap_percent(void) {
    FILE *f = fopen("/app/tor_data/tor.log", "r");
    if (!f) return 0;
    char line[512];
    int percent = 0;
    while (fgets(line, sizeof(line), f)) {
        char *p = strstr(line, "Bootstrapped ");
        if (p) {
            int val = atoi(p + 13);
            if (val > percent) {
                percent = val;
            }
        }
    }
    fclose(f);
    return percent;
}

int tor_is_bootstrapped(void) {
    if (getenv("MOCK_TOR") != NULL) return 1;
    return get_tor_bootstrap_percent() == 100;
}
