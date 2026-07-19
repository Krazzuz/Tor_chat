#ifndef TOR_UTILS_H
#define TOR_UTILS_H

extern int tor_started;

int get_tor_bootstrap_percent(void);
int tor_is_bootstrapped(void);

#endif
