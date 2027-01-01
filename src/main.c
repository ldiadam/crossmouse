#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "app.h"
#include "net.h"
#include "platform.h"
#include "ui.h"

#ifdef _WIN32
#include <windows.h>
#include "service_win.h"
#endif

static void print_usage(const char *prog) {
    printf(
        "Usage:\n"
        "  %s                                  Launch Tray / Menu Bar UI\n"
        "  %s --master [options]               Run Master in CLI mode\n"
        "  %s --client [ip|auto] [options]     Run Client in CLI mode\n\n"
        "Options:\n"
        "  --edge left|right|top|bottom   Screen edge to switch to Client (default: right)\n"
        "  --offset <-100..100>           Edge alignment offset %% from center (default: 0)\n"
        "  --scale <50..200>              Client relative display scale %% (default: 100)\n"
        "  --port <port>                  TCP/UDP port (default: %d)\n"
        "  --max-file-mb <mb>             Max clipboard file size in MB (default: 100, 0=off)\n"
        "  --secret <psk>                 Pre-shared key (default: crossmouse)\n"
        "  --swap-cmd-ctrl                Swap Ctrl and Win/Cmd keys\n"
        "  --test-ping                    Run handshake + heartbeat test and exit\n"
#ifdef _WIN32
        "  --install-service              Install & start Windows Service (Admin)\n"
        "  --uninstall-service            Stop & remove Windows Service (Admin)\n"
#endif
        , prog, prog, prog, CM_DEFAULT_PORT);
}

static cm_edge_t parse_edge(const char *s) {
    if (strcmp(s, "left") == 0) return CM_EDGE_LEFT;
    if (strcmp(s, "right") == 0) return CM_EDGE_RIGHT;
    if (strcmp(s, "top") == 0) return CM_EDGE_TOP;
    if (strcmp(s, "bottom") == 0) return CM_EDGE_BOTTOM;
    return CM_EDGE_RIGHT;
}

static bool parse_args(int argc, char **argv, cm_config_t *cfg, bool *want_help) {
    *want_help = false;
    cm_config_defaults(cfg);

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--master") == 0) {
            cfg->role = ROLE_MASTER;
        } else if (strcmp(argv[i], "--client") == 0) {
            cfg->role = ROLE_CLIENT;
            if (i + 1 < argc && argv[i + 1][0] != '-') {
                snprintf(cfg->peer_host, sizeof(cfg->peer_host), "%s", argv[++i]);
            } else {
                snprintf(cfg->peer_host, sizeof(cfg->peer_host), "auto");
            }
        } else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            cfg->port = (uint16_t)atoi(argv[++i]);
        } else if (strcmp(argv[i], "--max-file-mb") == 0 && i + 1 < argc) {
            int mb = atoi(argv[++i]);
            if (mb >= 0 && mb <= CM_FILE_ABS_MAX_MB) cfg->max_file_mb = mb;
        } else if (strcmp(argv[i], "--edge") == 0 && i + 1 < argc) {
            cfg->edge = parse_edge(argv[++i]);
        } else if (strcmp(argv[i], "--offset") == 0 && i + 1 < argc) {
            cfg->edge_offset = cm_layout_clamp_i(atoi(argv[++i]), -100, 100);
        } else if (strcmp(argv[i], "--scale") == 0 && i + 1 < argc) {
            cfg->client_scale = cm_layout_clamp_i(atoi(argv[++i]), 50, 200);
        } else if (strcmp(argv[i], "--secret") == 0 && i + 1 < argc) {
            snprintf(cfg->secret, sizeof(cfg->secret), "%s", argv[++i]);
        } else if (strcmp(argv[i], "--swap-cmd-ctrl") == 0) {
            cfg->swap_cmd_ctrl = true;
        } else if (strcmp(argv[i], "--test-ping") == 0) {
            cfg->test_ping = true;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            *want_help = true;
            return false;
        } else if (strncmp(argv[i], "-psn_", 5) == 0) {
            continue;
        } else {
            fprintf(stderr, "Unknown or incomplete option: %s\n", argv[i]);
            return false;
        }
    }

    return true;
}

int main(int argc, char **argv) {
#ifdef _WIN32
    if (argc > 1 && GetStdHandle(STD_OUTPUT_HANDLE) == NULL &&
        AttachConsole(ATTACH_PARENT_PROCESS)) {
        freopen("CONOUT$", "w", stdout);
        freopen("CONOUT$", "w", stderr);
    }

    if (argc >= 2) {
        if (strcmp(argv[1], "--install-service") == 0) {
            return cm_service_install() ? 0 : 1;
        }
        if (strcmp(argv[1], "--uninstall-service") == 0) {
            return cm_service_uninstall() ? 0 : 1;
        }
        if (strcmp(argv[1], "--service") == 0) {
            return cm_service_run_dispatcher();
        }
        if (strcmp(argv[1], "--service-worker") == 0) {
            if (!cm_net_init() || !cm_platform_init()) return 1;
            int wrc = cm_service_run_worker();
            cm_platform_shutdown();
            cm_net_cleanup();
            return wrc;
        }
    }
#endif

    cm_config_t cfg;
    bool want_help = false;
    if (!parse_args(argc, argv, &cfg, &want_help)) {
        print_usage(argv[0]);
        return want_help ? 0 : 1;
    }

    if (!cm_net_init() || !cm_platform_init()) {
        fprintf(stderr, "Failed to initialize platform/network\n");
        return 1;
    }

    int rc = 0;
    if (cfg.role == ROLE_NONE) {
        cm_config_load(&cfg);
        rc = cm_ui_run(&cfg);
    } else {
        int w = 0, h = 0;
        cm_platform_get_screen_size(&w, &h);
        printf("[crossmouse] Screen: %dx%d | Role: %s\n",
               w, h, cfg.role == ROLE_MASTER ? "master" : "client");
        rc = cm_app_run_cli(&cfg);
    }

    cm_platform_shutdown();
    cm_net_cleanup();
    return rc;
}
