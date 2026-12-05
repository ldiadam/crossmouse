#include "app.h"
#include "net.h"
#include "platform.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#endif

static struct {
    cm_config_t cfg;
    atomic_bool running;
    atomic_bool stop_requested;
    cm_socket_t listen_sock;
    cm_socket_t active_sock;
    char status[256];
#ifdef _WIN32
    CRITICAL_SECTION status_lock;
    HANDLE worker;
#else
    pthread_mutex_t status_lock;
    pthread_t worker;
#endif
    bool lock_init;
} g_app = {
    .listen_sock = CM_INVALID_SOCKET,
    .active_sock = CM_INVALID_SOCKET
};

static void ensure_lock(void) {
    if (!g_app.lock_init) {
#ifdef _WIN32
        InitializeCriticalSection(&g_app.status_lock);
#else
        pthread_mutex_init(&g_app.status_lock, NULL);
#endif
        g_app.lock_init = true;
    }
}

static void set_status(const char *fmt, const char *arg) {
    ensure_lock();
#ifdef _WIN32
    EnterCriticalSection(&g_app.status_lock);
#else
    pthread_mutex_lock(&g_app.status_lock);
#endif
    if (arg) {
        snprintf(g_app.status, sizeof(g_app.status), fmt, arg);
    } else {
        snprintf(g_app.status, sizeof(g_app.status), "%s", fmt);
    }
#ifdef _WIN32
    LeaveCriticalSection(&g_app.status_lock);
#else
    pthread_mutex_unlock(&g_app.status_lock);
#endif
}

void cm_app_get_status(char *buf, size_t len) {
    if (!buf || len == 0) return;
    ensure_lock();
#ifdef _WIN32
    EnterCriticalSection(&g_app.status_lock);
#else
    pthread_mutex_lock(&g_app.status_lock);
#endif
    snprintf(buf, len, "%s", g_app.status[0] ? g_app.status : "Stopped");
#ifdef _WIN32
    LeaveCriticalSection(&g_app.status_lock);
#else
    pthread_mutex_unlock(&g_app.status_lock);
#endif
}

bool cm_app_is_running(void) {
    return atomic_load(&g_app.running);
}

bool cm_app_get_log_path(char *buf, size_t len) {
    if (!buf || len == 0) return false;
#ifdef _WIN32
    const char *tmp = getenv("TEMP");
    if (!tmp || !tmp[0]) tmp = getenv("TMP");
    if (!tmp || !tmp[0]) tmp = ".";
    snprintf(buf, len, "%s\\crossmouse.log", tmp);
    return true;
#else
    snprintf(buf, len, "/tmp/crossmouse.log");
    return true;
#endif
}

void cm_config_defaults(cm_config_t *cfg) {
    memset(cfg, 0, sizeof(*cfg));
    cfg->role = ROLE_NONE;
    cfg->edge = CM_EDGE_RIGHT;
    cfg->edge_offset = 0;
    cfg->client_scale = 100;
    cfg->port = CM_DEFAULT_PORT;
    cfg->swap_cmd_ctrl = false;
    cfg->test_ping = false;
    snprintf(cfg->peer_host, sizeof(cfg->peer_host), "auto");
    snprintf(cfg->secret, sizeof(cfg->secret), "crossmouse");
}

static bool get_config_path(char *out, size_t len) {
#ifdef _WIN32
    const char *appdata = getenv("APPDATA");
    if (!appdata || !appdata[0]) appdata = getenv("USERPROFILE");
    if (!appdata || !appdata[0]) return false;
    snprintf(out, len, "%s\\crossmouse.conf", appdata);
    return true;
#else
    const char *home = getenv("HOME");
    if (!home || !home[0]) return false;
    snprintf(out, len, "%s/.crossmouse.conf", home);
    return true;
#endif
}

static cm_edge_t edge_from_str(const char *s) {
    if (strcmp(s, "left") == 0) return CM_EDGE_LEFT;
    if (strcmp(s, "top") == 0) return CM_EDGE_TOP;
    if (strcmp(s, "bottom") == 0) return CM_EDGE_BOTTOM;
    return CM_EDGE_RIGHT;
}

static const char *edge_to_str(cm_edge_t edge) {
    switch (edge) {
        case CM_EDGE_LEFT: return "left";
        case CM_EDGE_TOP: return "top";
        case CM_EDGE_BOTTOM: return "bottom";
        default: return "right";
    }
}

void cm_config_load(cm_config_t *cfg) {
    cm_config_defaults(cfg);
    char path[512];
    if (!get_config_path(path, sizeof(path))) return;

    FILE *fp = fopen(path, "r");
    if (!fp) return;

    char line[256];
    while (fgets(line, sizeof(line), fp)) {
        size_t n = strlen(line);
        while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) {
            line[--n] = '\0';
        }
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char *k = line;
        const char *v = eq + 1;

        if (strcmp(k, "role") == 0) {
            if (strcmp(v, "master") == 0) cfg->role = ROLE_MASTER;
            else if (strcmp(v, "client") == 0) cfg->role = ROLE_CLIENT;
        } else if (strcmp(k, "edge") == 0) {
            cfg->edge = edge_from_str(v);
        } else if (strcmp(k, "edge_offset") == 0) {
            cfg->edge_offset = cm_layout_clamp_i(atoi(v), -100, 100);
        } else if (strcmp(k, "client_scale") == 0) {
            cfg->client_scale = cm_layout_clamp_i(atoi(v), 50, 200);
        } else if (strcmp(k, "port") == 0) {
            int p = atoi(v);
            if (p > 0 && p <= 65535) cfg->port = (uint16_t)p;
        } else if (strcmp(k, "swap_cmd_ctrl") == 0) {
            cfg->swap_cmd_ctrl = (atoi(v) != 0);
        } else if (strcmp(k, "peer_host") == 0 && v[0]) {
            snprintf(cfg->peer_host, sizeof(cfg->peer_host), "%s", v);
        } else if (strcmp(k, "secret") == 0 && v[0]) {
            snprintf(cfg->secret, sizeof(cfg->secret), "%s", v);
        }
    }
    fclose(fp);
}

void cm_config_save(const cm_config_t *cfg) {
    char path[512];
    if (!get_config_path(path, sizeof(path))) return;

    FILE *fp = fopen(path, "w");
    if (!fp) return;
    fprintf(fp, "role=%s\n", cfg->role == ROLE_MASTER ? "master" : "client");
    fprintf(fp, "edge=%s\n", edge_to_str(cfg->edge));
    fprintf(fp, "edge_offset=%d\n", cm_layout_clamp_i(cfg->edge_offset, -100, 100));
    fprintf(fp, "client_scale=%d\n", cm_layout_clamp_i(cfg->client_scale > 0 ? cfg->client_scale : 100, 50, 200));
    fprintf(fp, "port=%u\n", (unsigned)cfg->port);
    fprintf(fp, "swap_cmd_ctrl=%d\n", cfg->swap_cmd_ctrl ? 1 : 0);
    fprintf(fp, "peer_host=%s\n", cfg->peer_host[0] ? cfg->peer_host : "auto");
    fprintf(fp, "secret=%s\n", cfg->secret[0] ? cfg->secret : "crossmouse");
    fclose(fp);
}

static int run_master(const cm_config_t *cfg) {
    cm_socket_t listen_sock = cm_tcp_listen(cfg->port);
    if (listen_sock == CM_INVALID_SOCKET) {
        set_status("Master: Port %u in use", NULL);
        fprintf(stderr, "[master] Failed to listen on port %u\n", cfg->port);
        return 1;
    }
    g_app.listen_sock = listen_sock;
    cm_discover_responder_start(cfg->port);

    char lan_ip[64];
    bool has_lan_ip = cm_net_get_local_ip(lan_ip, sizeof(lan_ip));

    do {
        if (atomic_load(&g_app.stop_requested)) break;

        if (has_lan_ip) {
            set_status("Master: Waiting (%s)", lan_ip);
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
            set_status("Master: Waiting for client", NULL);
            printf("[master] Listening on 0.0.0.0:%u (waiting for client)...\n", cfg->port);
        }
        fflush(stdout);

        char peer_ip[64];
        cm_socket_t client = cm_tcp_accept(listen_sock, peer_ip, sizeof(peer_ip));
        if (client == CM_INVALID_SOCKET) {
            if (!atomic_load(&g_app.stop_requested)) {
                fprintf(stderr, "[master] Accept failed\n");
            }
            break;
        }
        g_app.active_sock = client;

        if (!cm_handshake_server(client, cfg->secret)) {
            fprintf(stderr, "[master] Handshake rejected from %s\n", peer_ip);
            g_app.active_sock = CM_INVALID_SOCKET;
            cm_tcp_close(client);
            continue;
        }

        set_status("Master: Connected (%s)", peer_ip);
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
            cm_layout_t layout = {
                .edge = cfg->edge,
                .edge_offset = cfg->edge_offset,
                .client_scale = cfg->client_scale
            };
            cm_layout_normalize(&layout);
            cm_platform_run_master(client, &layout, cfg->swap_cmd_ctrl);
            printf("[master] Client disconnected\n");
        }

        g_app.active_sock = CM_INVALID_SOCKET;
        cm_tcp_close(client);
    } while (!cfg->test_ping && !atomic_load(&g_app.stop_requested));

    g_app.listen_sock = CM_INVALID_SOCKET;
    cm_tcp_close(listen_sock);
    return 0;
}

static int run_client(const cm_config_t *cfg) {
    while (!atomic_load(&g_app.stop_requested)) {
        char discovered_ip[64];
        const char *target_host = cfg->peer_host;
        if (!target_host[0] || strcmp(target_host, "auto") == 0) {
            set_status("Client: Searching LAN...", NULL);
            printf("[client] Searching for Master on LAN (UDP:%u)...\n", cfg->port);
            fflush(stdout);
            if (!cm_discover_master(cfg->port, discovered_ip, sizeof(discovered_ip), 1200)) {
                if (cfg->test_ping) {
                    fprintf(stderr, "[client] No Master found on LAN\n");
                    return 1;
                }
                continue;
            }
            target_host = discovered_ip;
            printf("[client] Found Master at %s\n", target_host);
        }

        set_status("Client: Connecting (%s)", target_host);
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
        g_app.active_sock = sock;

        if (!cm_handshake_client(sock, cfg->secret)) {
            fprintf(stderr, "[client] Handshake rejected by master\n");
            g_app.active_sock = CM_INVALID_SOCKET;
            cm_tcp_close(sock);
            if (cfg->test_ping) return 1;
            cm_sleep_ms(1000);
            continue;
        }

        set_status("Client: Connected (%s)", target_host);
        printf("[client] Connected and authenticated!\n");
        fflush(stdout);

        if (cfg->test_ping) {
            cm_event_t evt;
            if (cm_recv_event(sock, &evt) && evt.type == CM_EVT_HEARTBEAT) {
                printf("[client] Received test heartbeat, sending ack...\n");
                cm_send_event(sock, &evt);
            }
            g_app.active_sock = CM_INVALID_SOCKET;
            cm_tcp_close(sock);
            return 0;
        }

        cm_platform_client_reset(cfg->swap_cmd_ctrl);

        int cw = 0, ch = 0;
        if (cm_platform_get_screen_size(&cw, &ch) && cw > 0 && ch > 0) {
            cm_event_t info = {
                .type = CM_EVT_SCREEN_INFO,
                .x = (int32_t)cw,
                .y = (int32_t)ch
            };
            cm_send_event(sock, &info);
        }

        cm_event_t evt;
        while (!atomic_load(&g_app.stop_requested) && cm_recv_event(sock, &evt)) {
            cm_platform_inject_event(sock, &evt);
        }

        printf("[client] Disconnected from master. Reconnecting in 1s...\n");
        g_app.active_sock = CM_INVALID_SOCKET;
        cm_tcp_close(sock);
        if (!atomic_load(&g_app.stop_requested)) {
            cm_sleep_ms(1000);
        }
    }
    return 0;
}

int cm_app_run_cli(const cm_config_t *cfg) {
    atomic_store(&g_app.stop_requested, false);
    g_app.cfg = *cfg;
    return (cfg->role == ROLE_MASTER) ? run_master(&g_app.cfg) : run_client(&g_app.cfg);
}

#ifdef _WIN32
static DWORD WINAPI app_worker_thread(LPVOID arg) {
#else
static void *app_worker_thread(void *arg) {
#endif
    (void)arg;
    if (g_app.cfg.role == ROLE_MASTER) {
        run_master(&g_app.cfg);
    } else {
        run_client(&g_app.cfg);
    }
    atomic_store(&g_app.running, false);
    return 0;
}

bool cm_app_start(const cm_config_t *cfg) {
    cm_app_stop();
    ensure_lock();
    g_app.cfg = *cfg;
    if (g_app.cfg.role == ROLE_NONE) {
        g_app.cfg.role = ROLE_MASTER;
    }
    atomic_store(&g_app.stop_requested, false);
    atomic_store(&g_app.running, true);
    set_status("Starting...", NULL);

#ifdef _WIN32
    g_app.worker = CreateThread(NULL, 0, app_worker_thread, NULL, 0, NULL);
    if (!g_app.worker) {
        atomic_store(&g_app.running, false);
        return false;
    }
#else
    if (pthread_create(&g_app.worker, NULL, app_worker_thread, NULL) != 0) {
        atomic_store(&g_app.running, false);
        return false;
    }
#endif
    return true;
}

void cm_app_stop(void) {
    if (!atomic_load(&g_app.running)) return;

    atomic_store(&g_app.stop_requested, true);
    cm_platform_stop_master();

    if (g_app.active_sock != CM_INVALID_SOCKET) {
        cm_tcp_close(g_app.active_sock);
        g_app.active_sock = CM_INVALID_SOCKET;
    }
    if (g_app.listen_sock != CM_INVALID_SOCKET) {
        cm_tcp_close(g_app.listen_sock);
        g_app.listen_sock = CM_INVALID_SOCKET;
    }

#ifdef _WIN32
    if (g_app.worker) {
        WaitForSingleObject(g_app.worker, 3000);
        CloseHandle(g_app.worker);
        g_app.worker = NULL;
    }
#else
    pthread_join(g_app.worker, NULL);
#endif
    atomic_store(&g_app.running, false);
    set_status("Stopped", NULL);
}

void cm_app_update_layout(cm_edge_t edge, int edge_offset, int client_scale) {
    cm_layout_t layout = {
        .edge = edge,
        .edge_offset = edge_offset,
        .client_scale = client_scale
    };
    cm_layout_normalize(&layout);
    g_app.cfg.edge = layout.edge;
    g_app.cfg.edge_offset = layout.edge_offset;
    g_app.cfg.client_scale = layout.client_scale;
    cm_platform_update_master_layout(&layout);
}

bool cm_app_get_peer_screen(int *width, int *height) {
    return cm_platform_get_peer_screen_size(width, height);
}
