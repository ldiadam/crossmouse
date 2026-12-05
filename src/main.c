#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "net.h"
#include "platform.h"
#include "protocol.h"

typedef enum {
    ROLE_NONE = 0,
    ROLE_MASTER,
    ROLE_CLIENT
} cm_role_t;

typedef struct {
    cm_role_t role;
    const char *peer_host;
    uint16_t port;
    cm_edge_t edge;
    const char *secret;
    bool swap_cmd_ctrl;
    bool test_ping;
} cm_config_t;

static void print_usage(const char *prog) {
    fprintf(stderr,
        "Usage:\n"
        "  %s --master [--port <port>] [--edge left|right|top|bottom] [--secret <psk>] [--swap-cmd-ctrl]\n"
        "  %s --client <master-ip> [--port <port>] [--secret <psk>] [--swap-cmd-ctrl]\n",
        prog, prog);
}

static cm_edge_t parse_edge(const char *s) {
    if (strcmp(s, "left") == 0) return CM_EDGE_LEFT;
    if (strcmp(s, "right") == 0) return CM_EDGE_RIGHT;
    if (strcmp(s, "top") == 0) return CM_EDGE_TOP;
    if (strcmp(s, "bottom") == 0) return CM_EDGE_BOTTOM;
    return CM_EDGE_RIGHT;
}

static bool parse_args(int argc, char **argv, cm_config_t *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    cfg->port = CM_DEFAULT_PORT;
    cfg->edge = CM_EDGE_RIGHT;
    cfg->secret = "crossmouse";

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--master") == 0) {
            cfg->role = ROLE_MASTER;
        } else if (strcmp(argv[i], "--client") == 0) {
            cfg->role = ROLE_CLIENT;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                cfg->peer_host = argv[++i];
            } else {
                cfg->peer_host = "auto";
            }
        } else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            cfg->port = (uint16_t)atoi(argv[++i]);
        } else if (strcmp(argv[i], "--edge") == 0 && i + 1 < argc) {
            cfg->edge = parse_edge(argv[++i]);
        } else if (strcmp(argv[i], "--secret") == 0 && i + 1 < argc) {
            cfg->secret = argv[++i];
        } else if (strcmp(argv[i], "--swap-cmd-ctrl") == 0) {
            cfg->swap_cmd_ctrl = true;
        } else if (strcmp(argv[i], "--test-ping") == 0) {
            cfg->test_ping = true;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            return false;
        } else if (strncmp(argv[i], "-psn_", 5) == 0) {
            continue;
        } else {
            fprintf(stderr, "Unknown or incomplete option: %s\n", argv[i]);
            return false;
        }
    }

    if (cfg->role == ROLE_NONE && argc > 0 && argv[0] &&
        strstr(argv[0], ".app/Contents/MacOS/") != NULL) {
        cfg->role = ROLE_MASTER;
    }

    return cfg->role != ROLE_NONE;
}

static int run_master(const cm_config_t *cfg) {
    cm_socket_t listen_sock = cm_tcp_listen(cfg->port);
    if (listen_sock == CM_INVALID_SOCKET) {
        fprintf(stderr, "[master] Failed to listen on port %u\n", cfg->port);
        return 1;
    }

    cm_discover_responder_start(cfg->port);

    char lan_ip[64];
    bool has_lan_ip = cm_net_get_local_ip(lan_ip, sizeof(lan_ip));

    do {
        if (has_lan_ip) {
            printf("[master] Listening on 0.0.0.0:%u | LAN IP: %s (waiting for client)...\n",
                   cfg->port, lan_ip);
            if (!cfg->test_ping) {
                printf("[master] Connect client: crossmouse --client %s", lan_ip);
                if (cfg->port != CM_DEFAULT_PORT) {
                    printf(" --port %u", cfg->port);
                }
                printf("\n");
            }
        } else {
            printf("[master] Listening on 0.0.0.0:%u (waiting for client)...\n", cfg->port);
        }
        fflush(stdout);

        char peer_ip[64];
        cm_socket_t client = cm_tcp_accept(listen_sock, peer_ip, sizeof(peer_ip));
        if (client == CM_INVALID_SOCKET) {
            fprintf(stderr, "[master] Accept failed\n");
            break;
        }

        if (!cm_handshake_server(client, cfg->secret)) {
            fprintf(stderr, "[master] Handshake rejected from %s\n", peer_ip);
            cm_tcp_close(client);
            continue;
        }

        printf("[master] Client connected and authenticated: %s\n", peer_ip);
        fflush(stdout);

        if (cfg->test_ping) {
            cm_event_t hb = { .type = CM_EVT_HEARTBEAT, .x = 42, .y = 99 };
            if (cm_send_event(client, &hb)) {
                printf("[master] Sent test heartbeat\n");
            }
            cm_event_t reply;
            if (cm_recv_event(client, &reply) && reply.type == CM_EVT_HEARTBEAT) {
                printf("[master] Received heartbeat ack (x=%d, y=%d)\n", reply.x, reply.y);
            }
        } else {
            cm_platform_run_master(client, cfg->edge, cfg->swap_cmd_ctrl);
            printf("[master] Client disconnected\n");
        }

        cm_tcp_close(client);
    } while (!cfg->test_ping);

    cm_tcp_close(listen_sock);
    return 0;
}

static int run_client(const cm_config_t *cfg) {
    for (;;) {
        char discovered_ip[64];
        const char *target_host = cfg->peer_host;
        if (!target_host || strcmp(target_host, "auto") == 0) {
            printf("[client] Searching for Master on LAN (UDP:%u)...\n", cfg->port);
            fflush(stdout);
            if (!cm_discover_master(cfg->port, discovered_ip, sizeof(discovered_ip), 1500)) {
                if (cfg->test_ping) {
                    fprintf(stderr, "[client] No Master found on LAN\n");
                    return 1;
                }
                continue;
            }
            target_host = discovered_ip;
            printf("[client] Found Master at %s\n", target_host);
        }

        printf("[client] Connecting to %s:%u...\n", target_host, cfg->port);
        fflush(stdout);

        cm_socket_t sock = cm_tcp_connect(target_host, cfg->port);
        if (sock == CM_INVALID_SOCKET) {
            if (cfg->test_ping) {
                fprintf(stderr, "[client] Connection failed\n");
                return 1;
            }
            cm_sleep_ms(1000);
            continue;
        }

        if (!cm_handshake_client(sock, cfg->secret)) {
            fprintf(stderr, "[client] Handshake rejected by master\n");
            cm_tcp_close(sock);
            return 1;
        }

        printf("[client] Connected and authenticated!\n");
        fflush(stdout);

        cm_platform_client_reset(cfg->swap_cmd_ctrl);

        cm_event_t evt;
        while (cm_recv_event(sock, &evt)) {
            if (evt.type == CM_EVT_HEARTBEAT) {
                if (evt.x == 42) {
                    printf("[client] Received test heartbeat, sending ack...\n");
                    cm_send_event(sock, &evt);
                    cm_tcp_close(sock);
                    return 0;
                }
                continue;
            }
            cm_platform_inject_event(sock, &evt);
        }

        printf("[client] Disconnected from master, retrying in 1s...\n");
        fflush(stdout);
        cm_tcp_close(sock);
        cm_sleep_ms(1000);
    }
}

int main(int argc, char **argv) {
    cm_config_t cfg;
    if (!parse_args(argc, argv, &cfg)) {
        print_usage(argv[0]);
        return 1;
    }

    if (!cm_net_init() || !cm_platform_init()) {
        fprintf(stderr, "Initialization failed\n");
        return 1;
    }

    int w = 0, h = 0;
    cm_platform_get_screen_size(&w, &h);
    printf("[crossmouse] Screen: %dx%d | Role: %s\n",
           w, h, cfg.role == ROLE_MASTER ? "master" : "client");

    int rc = (cfg.role == ROLE_MASTER) ? run_master(&cfg) : run_client(&cfg);

    cm_platform_shutdown();
    cm_net_cleanup();
    return rc;
}
