#include "tor_socks.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>

#ifdef _WIN32
    #include <winsock.h>
    #include <ws2tcpip.h>
    typedef int socklen_t;
#else
    #include <sys/socket.h> // Network functions
    #include <netinet/in.h> // IP address and Ports
    #include <arpa/inet.h> // Makes the IP address readable for the computer
    #include <unistd.h> //closing Socket
    #include <sys/time.h> // For struct timeval
    #include <netdb.h>
    #define closesocket close
#endif

#define TOR_HOST "127.0.0.1"
#define TOR_PORT 9050 // Standard SOCKS5 Port





int tor_connect(const char *onion_host, int dest_port) {
    return tor_connect_no_clear(onion_host, dest_port);
}

int tor_connect_no_clear(const char *onion_host, int dest_port) {
    int fd;
    struct sockaddr_in tor_addr;

    if (getenv("MOCK_TOR") != NULL) {
        fd = socket(AF_INET, SOCK_STREAM, 0);
        if (fd == -1) return -1;
        
        struct sockaddr_in mock_addr;
        memset(&mock_addr, 0, sizeof(mock_addr));
        mock_addr.sin_family = AF_INET;
        mock_addr.sin_port = htons(dest_port);
        
        struct hostent *he = gethostbyname(onion_host);
        if (he == NULL) {
            closesocket(fd);
            return -1;
        }
        memcpy(&mock_addr.sin_addr, he->h_addr_list[0], he->h_length);
        
        if (connect(fd, (struct sockaddr *)&mock_addr, sizeof(mock_addr)) == 0) {
            return fd;
        }
        closesocket(fd);
        return -1;
    }

    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd == -1) {
        printf("Error opening Socket\n");
        return -1;
    }

#ifndef _WIN32
    struct timeval tv = {30, 0}; // 30 second timeout for Tor connections
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#else
    DWORD tv = 30000; // 30 seconds in milliseconds
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, (const char*)&tv, sizeof(tv));
#endif

    memset(&tor_addr, 0, sizeof(tor_addr));

    tor_addr.sin_family = AF_INET;
    tor_addr.sin_port = htons(TOR_PORT);
    tor_addr.sin_addr.s_addr = inet_addr(TOR_HOST);

    if (connect(fd, (struct sockaddr *) &tor_addr, sizeof(tor_addr))) {
        perror("Connect to TOR");
        closesocket(fd);
        return -1;
    }

    unsigned char greeting[3] = {0x05, 0x01, 0x00};
    send(fd, (char *)greeting, 3, 0);

    unsigned char choice[2] = {0};
    if (recv(fd, (char *)choice, 2, 0) != 2 || choice[1] != 0x00) {
        fprintf(stderr, "SOCKS5: greeting rejected\n");
        closesocket(fd);
        return -1;
    }

    size_t host_len = strlen(onion_host);
    if (host_len > 255) {
        fprintf(stderr, "hostname too long\n");
        closesocket(fd);
        return -1;
    }

    unsigned char request[4 + 1 + 255 + 2];
    int request_Index = 0;

    request[request_Index++] = 0x05;
    request[request_Index++] = 0x01;
    request[request_Index++] = 0x00;
    request[request_Index++] = 0x03;
    request[request_Index++] = (unsigned char) host_len;

    memcpy(&request[request_Index], onion_host, host_len);
    request_Index += (int)host_len;
    request[request_Index++] = (dest_port >> 8) & 0xFF;
    request[request_Index++] = dest_port        & 0xFF;

    if (send(fd, (char*)request, request_Index, 0) != request_Index) {
        perror("SOCKS5 conncet request");
        closesocket(fd);
        return -1;
    }
    unsigned char response[10] = {0};
    if (recv(fd, (char *)response, 10, 0) < 4) {
        perror("SOCKS5 conncet response");
        closesocket(fd);
        return -1;
    }
    if (response[1] != 0x00) {
        fprintf(stderr, "SOCKS5: Connection failed, code 0x%02x\n", response[1]);    
        closesocket(fd);
        return -1;
    }
    return fd;
}

void tor_clear_cache(void) {
    if (getenv("MOCK_TOR") != NULL) return;
    int fd;
    struct sockaddr_in control_addr;

    fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd == -1) {
        return;
    }

#ifndef _WIN32
    struct timeval tv = {2, 0}; // 2 second timeout for ControlPort commands
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#else
    DWORD tv = 2000;
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, (const char*)&tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, (const char*)&tv, sizeof(tv));
#endif

    memset(&control_addr, 0, sizeof(control_addr));
    control_addr.sin_family = AF_INET;
    control_addr.sin_port = htons(9051);
    control_addr.sin_addr.s_addr = inet_addr("127.0.0.1");

    if (connect(fd, (struct sockaddr *)&control_addr, sizeof(control_addr))) {
        closesocket(fd);
        return;
    }

    const char *auth_cmd = "AUTHENTICATE\r\n";
    if (send(fd, auth_cmd, strlen(auth_cmd), 0) != (ssize_t)strlen(auth_cmd)) {
        closesocket(fd);
        return;
    }

    char response[256] = {0};
    ssize_t n = recv(fd, response, sizeof(response) - 1, 0);
    if (n <= 0 || strncmp(response, "250", 3) != 0) {
        closesocket(fd);
        return;
    }

    const char *signal_cmd = "SIGNAL NEWNYM\r\n";
    send(fd, signal_cmd, strlen(signal_cmd), 0);

    // Read the response to clear the buffer but we don't care if it's rate-limited (551)
    memset(response, 0, sizeof(response));
    n = recv(fd, response, sizeof(response) - 1, 0);

    const char *quit_cmd = "QUIT\r\n";
    send(fd, quit_cmd, strlen(quit_cmd), 0);

    closesocket(fd);
    printf("Tor cache cleared successfully\n");
    fflush(stdout);
}
