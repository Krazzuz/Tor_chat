#include "config.h"
#include "utils.h"
#include "tor_utils.h"
#include "peers.h"
#include "sessions.h"
#include "queue.h"
#include "p2p_listener.h"
#include "ws_handlers.h"
#include "file_sharing.h"
#include "groups.h"

#include <libwebsockets.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pthread.h>

int interrupted = 0;
char our_onion[ONION_LEN] = {0};
struct lws_context *lws_ctx = NULL;
struct lws *ws_client = NULL;
int p2p_listen_fd = -1;

static void on_sigint(int sig) { (void)sig; interrupted = 1; }

int main(void)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    setvbuf(stderr, NULL, _IONBF, 0);

    signal(SIGINT, on_sigint);
    printf("Server starting up...\n");
    fflush(stdout);

    if (sodium_init() < 0) {
        fprintf(stderr, "libsodium initialization failed\n");
        return 1;
    }
    load_or_generate_keys();

    load_our_onion();
    load_peers();
    load_groups();

    p2p_listen_fd = setup_p2p_listener();
    if (p2p_listen_fd < 0)
        return 1;

    static const struct lws_protocol_vhost_options mime_catchall = {
        .next = NULL,
        .options = NULL,
        .name = "*",
        .value = "application/octet-stream"
    };

    static const struct lws_http_mount mount_data = {
        .mountpoint      = "/downloads",
        .mountpoint_len  = 10,
        .origin          = "/data",
        .def             = NULL,
        .origin_protocol = LWSMPRO_FILE,
        .extra_mimetypes = &mime_catchall,
    };

    static const struct lws_http_mount mount = {
        .mountpoint      = "/",
        .mountpoint_len  = 1,
        .origin          = "./web",
        .def             = "index.html",
        .origin_protocol = LWSMPRO_FILE,
        .mount_next      = &mount_data,
    };

    struct lws_context_creation_info info;
    memset(&info, 0, sizeof(info));
    info.port      = 8080;
    info.protocols = protocols;
    info.options   = LWS_SERVER_OPTION_ALLOW_LISTEN_SHARE;
    info.mounts    = &mount;

    lws_ctx = lws_create_context(&info);
    if (!lws_ctx) {
        fprintf(stderr, "lws_create_context failed\n");
        return 1;
    }
    
    file_share_init(lws_ctx, queue_push);

    printf("UI on http://localhost:8080  |  P2P on :9001  (Ctrl-C to quit)\n");
    fflush(stdout);

    pthread_t p2p_thread;
    if (pthread_create(&p2p_thread, NULL, p2p_listener_thread, lws_ctx) != 0) {
        fprintf(stderr, "Failed to create P2P listener thread\n");
        lws_context_destroy(lws_ctx);
        close(p2p_listen_fd);
        return 1;
    }

    printf("Entering main service loop\n");
    fflush(stdout);

    while (!interrupted) {
        lws_service(lws_ctx, 1000);
    }

    printf("Shutting down server...\n");
    fflush(stdout);

    interrupted = 1;
    if (lws_ctx) {
        lws_cancel_service(lws_ctx);
    }
    close(p2p_listen_fd);
    pthread_join(p2p_thread, NULL);

    lws_context_destroy(lws_ctx);
    printf("Server shutdown complete.\n");
    fflush(stdout);
    return 0;
}
