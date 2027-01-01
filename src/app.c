#include "app.h"
#include "net.h"
#include "platform.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include "service_win.h"
#else
#include <pthread.h>
#endif

static bool g_service_mode = false;

void cm_config_set_service_mode(bool enabled) {
    g_service_mode = enabled;
}

bool cm_config_is_service_mode(void) {
    return g_service_mode;
}

static struct {
    cm_config_t cfg;
    atomic_bool running;
    atomic_bool stop_requested;
    atomic_bool master_listening;
    atomic_bool peer_outdated;
    cm_socket_t listen_sock;
    cm_socket_t active_sock;
    char lan_ip[64];
    char status[256];
    char transfer_status[160];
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

static void lock_status(void) {
    ensure_lock();
#ifdef _WIN32
    EnterCriticalSection(&g_app.status_lock);
#else
    pthread_mutex_lock(&g_app.status_lock);
#endif
}

static void unlock_status(void) {
#ifdef _WIN32
    LeaveCriticalSection(&g_app.status_lock);
#else
    pthread_mutex_unlock(&g_app.status_lock);
#endif
}

static void set_status(const char *fmt, const char *arg) {
    lock_status();
    if (arg) {
        snprintf(g_app.status, sizeof(g_app.status), fmt, arg);
    } else {
        snprintf(g_app.status, sizeof(g_app.status), "%s", fmt);
    }
    unlock_status();
}

void cm_app_set_transfer_status(const char *status) {
    lock_status();
    if (status && status[0]) {
        snprintf(g_app.transfer_status, sizeof(g_app.transfer_status), "%s", status);
    } else {
        g_app.transfer_status[0] = '\0';
    }
    unlock_status();
}

int cm_app_get_max_file_mb(void) {
    int mb = g_app.cfg.max_file_mb;
    if (mb < 0) return 0;
    if (mb > CM_FILE_ABS_MAX_MB) return CM_FILE_ABS_MAX_MB;
    return mb;
}

void cm_app_get_status(char *buf, size_t len) {
    if (!buf || len == 0) return;

    lock_status();
    if (g_app.transfer_status[0]) {
        snprintf(buf, len, "%s", g_app.transfer_status);
        unlock_status();
        return;
    }
    unlock_status();

    if (atomic_load(&g_app.running) && atomic_load(&g_app.master_listening)) {
        cm_client_info_t clients[CM_MAX_CLIENTS];
        int count = cm_platform_master_get_clients(clients);
        if (count == 1) {
            for (int i = 0; i < CM_MAX_CLIENTS; i++) {
                if (clients[i].connected) {
                    snprintf(buf, len, "Master: Connected (%s)", clients[i].ip);
                    return;
                }
            }
        } else if (count > 1) {
            if (g_app.lan_ip[0]) {
                snprintf(buf, len, "Master: Connected (%d clients | %s)", count, g_app.lan_ip);
            } else {
                snprintf(buf, len, "Master: Connected (%d clients)", count);
            }
            return;
        } else {
            if (atomic_load(&g_app.peer_outdated)) {
                snprintf(buf, len, "Master: Update Client to v1.4+ (encrypted)");
                return;
            }
            if (g_app.lan_ip[0]) {
                snprintf(buf, len, "Master: Waiting (%s)", g_app.lan_ip);
            } else {
                snprintf(buf, len, "Master: Waiting for clients");
            }
            return;
        }
    }

    lock_status();
    snprintf(buf, len, "%s", g_app.status[0] ? g_app.status : "Stopped");
    unlock_status();
}

bool cm_app_is_running(void) {
    return atomic_load(&g_app.running);
}

bool cm_app_get_log_path(char *buf, size_t len) {
    if (!buf || len == 0) return false;
#ifdef _WIN32
    if (g_service_mode) {
        char dir[480];
        if (cm_service_get_data_dir(dir, sizeof(dir))) {
            snprintf(buf, len, "%s\\crossmouse.log", dir);
            return true;
        }
    }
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
    cfg->max_file_mb = CM_FILE_DEFAULT_MAX_MB;
    cfg->swap_cmd_ctrl = false;
    cfg->test_ping = false;
    snprintf(cfg->peer_host, sizeof(cfg->peer_host), "auto");
    snprintf(cfg->secret, sizeof(cfg->secret), "crossmouse");
}

static bool get_config_path(char *out, size_t len) {
#ifdef _WIN32
    if (g_service_mode) {
        char dir[480];
        if (cm_service_get_data_dir(dir, sizeof(dir))) {
            cm_service_ensure_data_dir();
            snprintf(out, len, "%s\\crossmouse.conf", dir);
            return true;
        }
    }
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

void cm_config_set_client_layout(cm_config_t *cfg, const char *ip, cm_edge_t edge, int edge_offset) {
    if (!cfg || !ip || !ip[0]) return;
    edge_offset = cm_layout_clamp_i(edge_offset, -100, 100);
    for (int i = 0; i < cfg->saved_client_count; i++) {
        if (strcmp(cfg->saved_clients[i].ip, ip) == 0) {
            cfg->saved_clients[i].edge = edge;
            cfg->saved_clients[i].edge_offset = edge_offset;
            return;
        }
    }
    if (cfg->saved_client_count < CM_MAX_SAVED_CLIENTS) {
        cm_saved_client_t *sc = &cfg->saved_clients[cfg->saved_client_count++];
        snprintf(sc->ip, sizeof(sc->ip), "%s", ip);
        sc->edge = edge;
        sc->edge_offset = edge_offset;
    }
}

bool cm_config_find_client_layout(const cm_config_t *cfg, const char *ip,
                                  cm_edge_t *out_edge, int *out_offset) {
    if (!cfg || !ip || !ip[0]) return false;
    for (int i = 0; i < cfg->saved_client_count; i++) {
        if (strcmp(cfg->saved_clients[i].ip, ip) == 0) {
            if (out_edge) *out_edge = cfg->saved_clients[i].edge;
            if (out_offset) *out_offset = cfg->saved_clients[i].edge_offset;
            return true;
        }
    }
    return false;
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
        } else if (strcmp(k, "max_file_mb") == 0) {
            int mb = atoi(v);
            if (mb >= 0 && mb <= CM_FILE_ABS_MAX_MB) cfg->max_file_mb = mb;
        } else if (strcmp(k, "swap_cmd_ctrl") == 0) {
            cfg->swap_cmd_ctrl = (atoi(v) != 0);
        } else if (strcmp(k, "peer_host") == 0 && v[0]) {
            snprintf(cfg->peer_host, sizeof(cfg->peer_host), "%s", v);
        } else if (strcmp(k, "secret") == 0 && v[0]) {
            snprintf(cfg->secret, sizeof(cfg->secret), "%s", v);
        } else if (strcmp(k, "client_layout") == 0) {
            char tmp[160];
            snprintf(tmp, sizeof(tmp), "%s", v);
            char *c1 = strchr(tmp, ',');
            if (c1) {
                *c1 = '\0';
                char *c2 = strchr(c1 + 1, ',');
                if (c2) {
                    *c2 = '\0';
                    cm_config_set_client_layout(cfg, tmp, edge_from_str(c1 + 1), atoi(c2 + 1));
                }
            }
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
    fprintf(fp, "max_file_mb=%d\n", cfg->max_file_mb);
    fprintf(fp, "swap_cmd_ctrl=%d\n", cfg->swap_cmd_ctrl ? 1 : 0);
    fprintf(fp, "peer_host=%s\n", cfg->peer_host[0] ? cfg->peer_host : "auto");
    fprintf(fp, "secret=%s\n", cfg->secret[0] ? cfg->secret : "crossmouse");
    for (int i = 0; i < cfg->saved_client_count; i++) {
        fprintf(fp, "client_layout=%s,%s,%d\n",
                cfg->saved_clients[i].ip,
                edge_to_str(cfg->saved_clients[i].edge),
                cm_layout_clamp_i(cfg->saved_clients[i].edge_offset, -100, 100));
    }
    fclose(fp);
}

static cm_layout_t pick_layout_for_client(const cm_config_t *cfg, const char *peer_ip) {
    cm_layout_t layout = {
        .edge = cfg->edge,
        .edge_offset = cfg->edge_offset,
        .client_scale = cfg->client_scale > 0 ? cfg->client_scale : 100
    };

    cm_edge_t saved_edge;
    int saved_off = 0;
    if (cm_config_find_client_layout(cfg, peer_ip, &saved_edge, &saved_off)) {
        layout.edge = saved_edge;
        layout.edge_offset = saved_off;
        cm_layout_normalize(&layout);
        return layout;
    }

    cm_client_info_t active[CM_MAX_CLIENTS];
    int count = cm_platform_master_get_clients(active);
    if (count > 0) {
        static const cm_edge_t pref[4] = {
            CM_EDGE_RIGHT, CM_EDGE_LEFT, CM_EDGE_TOP, CM_EDGE_BOTTOM
        };
        for (int p = 0; p < 4; p++) {
            bool used = false;
            for (int i = 0; i < CM_MAX_CLIENTS; i++) {
                if (active[i].connected && active[i].layout.edge == pref[p]) {
                    used = true;
                    break;
                }
            }
            if (!used) {
                layout.edge = pref[p];
                layout.edge_offset = 0;
                break;
            }
        }
    }

    cm_layout_normalize(&layout);
    return layout;
}

typedef struct {
    cm_socket_t listen_sock;
    const cm_config_t *cfg;
} master_accept_ctx_t;

#ifdef _WIN32
static DWORD WINAPI master_accept_thread(LPVOID arg) {
#else
static void *master_accept_thread(void *arg) {
#endif
    master_accept_ctx_t *ctx = (master_accept_ctx_t *)arg;
    while (!atomic_load(&g_app.stop_requested)) {
        char peer_ip[64];
        cm_socket_t client = cm_tcp_accept(ctx->listen_sock, peer_ip, sizeof(peer_ip));
        if (client == CM_INVALID_SOCKET) {
            if (!atomic_load(&g_app.stop_requested)) {
                fprintf(stderr, "[master] Accept stopped\n");
            }
            break;
        }

        char peer_name[64] = { 0 };
        bool outdated = false;
        if (!cm_handshake_server(client, ctx->cfg->secret, peer_name, sizeof(peer_name), &outdated)) {
            if (outdated) {
                atomic_store(&g_app.peer_outdated, true);
            } else {
                fprintf(stderr, "[master] Handshake rejected from %s\n", peer_ip);
            }
            cm_tcp_close(client);
            continue;
        }
        atomic_store(&g_app.peer_outdated, false);

        const char *client_id = peer_name[0] ? peer_name : peer_ip;
        cm_layout_t layout = pick_layout_for_client(ctx->cfg, client_id);
        int slot = cm_platform_master_add_client(client, client_id, &layout);
        if (slot < 0) {
            fprintf(stderr, "[master] Max clients (%d) reached; rejecting %s (%s)\n",
                    CM_MAX_CLIENTS, client_id, peer_ip);
            cm_tcp_close(client);
            continue;
        }

        printf("[master] Client #%d connected: %s (%s) on %s edge [AES-256]\n",
               slot + 2, client_id, peer_ip, edge_to_str(layout.edge));
        fflush(stdout);
    }
    return 0;
}

static int run_master(const cm_config_t *cfg) {
    cm_socket_t listen_sock = cm_tcp_listen(cfg->port);
    if (listen_sock == CM_INVALID_SOCKET) {
        set_status("Master: Port in use", NULL);
        fprintf(stderr, "[master] Failed to listen on port %u\n", cfg->port);
        return 1;
    }
    g_app.listen_sock = listen_sock;
    cm_discover_responder_start(cfg->port);

    g_app.lan_ip[0] = '\0';
    bool has_lan_ip = cm_net_get_local_ip(g_app.lan_ip, sizeof(g_app.lan_ip));

    if (has_lan_ip) {
        set_status("Master: Waiting (%s)", g_app.lan_ip);
        printf("[master] Listening on 0.0.0.0:%u | LAN IP: %s (up to %d clients)\n",
               cfg->port, g_app.lan_ip, CM_MAX_CLIENTS);
        if (!cfg->test_ping) {
            printf("[master] Connect client: crossmouse --client %s", g_app.lan_ip);
            if (cfg->port != CM_DEFAULT_PORT) {
                printf(" --port %u", cfg->port);
            }
            printf("\n");
        }
    } else {
        set_status("Master: Waiting for clients", NULL);
        printf("[master] Listening on 0.0.0.0:%u (up to %d clients)\n",
               cfg->port, CM_MAX_CLIENTS);
    }
    fflush(stdout);

    if (cfg->test_ping) {
        char peer_ip[64];
        char peer_name[64] = { 0 };
        cm_socket_t client = cm_tcp_accept(listen_sock, peer_ip, sizeof(peer_ip));
        if (client != CM_INVALID_SOCKET) {
            if (cm_handshake_server(client, cfg->secret, peer_name, sizeof(peer_name), NULL)) {
                cm_event_t hb = { .type = CM_EVT_HEARTBEAT, .x = 42, .y = 99 };
                if (cm_send_event(client, &hb)) {
                    printf("[master] Sent test heartbeat\n");
                }
                cm_event_t reply;
                if (cm_recv_event(client, &reply) && reply.type == CM_EVT_HEARTBEAT) {
                    printf("[master] Received heartbeat ack (x=%d, y=%d)\n", reply.x, reply.y);
                }
            }
            cm_tcp_close(client);
        }
        g_app.listen_sock = CM_INVALID_SOCKET;
        cm_tcp_close(listen_sock);
        return 0;
    }

    atomic_store(&g_app.master_listening, true);

    master_accept_ctx_t actx = { .listen_sock = listen_sock, .cfg = cfg };
#ifdef _WIN32
    HANDLE acc_thread = CreateThread(NULL, 0, master_accept_thread, &actx, 0, NULL);
#else
    pthread_t acc_thread;
    bool has_acc_thread = (pthread_create(&acc_thread, NULL, master_accept_thread, &actx) == 0);
#endif

    cm_platform_master_start(cfg->swap_cmd_ctrl);

    atomic_store(&g_app.master_listening, false);
    if (g_app.listen_sock != CM_INVALID_SOCKET) {
        cm_tcp_close(g_app.listen_sock);
        g_app.listen_sock = CM_INVALID_SOCKET;
    }

#ifdef _WIN32
    if (acc_thread) {
        WaitForSingleObject(acc_thread, 1500);
        CloseHandle(acc_thread);
    }
#else
    if (has_acc_thread) {
        pthread_join(acc_thread, NULL);
    }
#endif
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

        bool outdated = false;
        if (!cm_handshake_client(sock, cfg->secret, &outdated)) {
            if (outdated) {
                set_status("Client: Update Master to v1.4+ (encrypted)", NULL);
                fprintf(stderr, "[client] Master is on an older unencrypted version (<= v1.3). Please update Master to v1.4+.\n");
            } else {
                set_status("Client: Wrong secret / auth failed", NULL);
                fprintf(stderr, "[client] Handshake rejected (wrong secret)\n");
            }
            fflush(stderr);
            g_app.active_sock = CM_INVALID_SOCKET;
            cm_tcp_close(sock);
            if (cfg->test_ping) return 1;
            cm_sleep_ms(2500);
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
    atomic_store(&g_app.master_listening, false);
    atomic_store(&g_app.peer_outdated, false);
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
    atomic_store(&g_app.master_listening, false);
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

void cm_app_update_client_layout(int slot, cm_edge_t edge, int edge_offset) {
    cm_layout_t layout = {
        .edge = edge,
        .edge_offset = edge_offset,
        .client_scale = 100
    };
    cm_layout_normalize(&layout);

    if (slot >= 0 && slot < CM_MAX_CLIENTS) {
        cm_platform_master_update_client_layout(slot, &layout);
    } else {
        g_app.cfg.edge = layout.edge;
        g_app.cfg.edge_offset = layout.edge_offset;
    }
}

int cm_app_get_clients(cm_client_info_t out[CM_MAX_CLIENTS]) {
    return cm_platform_master_get_clients(out);
}

void cm_app_on_sleep_wake(void) {
    cm_platform_on_sleep_wake();
    if (g_app.active_sock != CM_INVALID_SOCKET) {
        cm_socket_t s = g_app.active_sock;
        g_app.active_sock = CM_INVALID_SOCKET;
        cm_tcp_close(s);
    }
    printf("[app] Sleep/Wake detected -> reset local input & stale connections\n");
    fflush(stdout);
}
