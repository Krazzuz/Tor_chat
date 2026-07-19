#ifndef TOR_SOCKS_H
#define TOR_SOCKS_H

int tor_connect(const char *onion_host, int dest_port);
int tor_connect_no_clear(const char *onion_host, int dest_port);
void tor_clear_cache(void);

#endif