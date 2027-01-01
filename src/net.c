#include "net.h"
#include "app.h"
#include "crypto.h"

#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <mstcpip.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <pthread.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

/* ---------------- Per-Socket Encrypted Transport Table ---------------- */

#define CM_CRYPTO_SLOTS 8

typedef struct {
    bool in_use;
    cm_socket_t sock;
    cm_crypto_ctx_t ctx;
    atomic_bool tx_streaming;
#ifdef _WIN32
    CRITICAL_SECTION tx_lock;
    CRITICAL_SECTION rx_lock;
    bool locks_init;
#else
    pthread_mutex_t tx_lock;
    pthread_mutex_t rx_lock;
    bool locks_init;
#endif
} cm_sock_crypto_t;

static cm_sock_crypto_t g_crypto_slots[CM_CRYPTO_SLOTS];
#ifdef _WIN32
static CRITICAL_SECTION g_crypto_tbl_lock;
static bool g_crypto_tbl_init = false;
#else
static pthread_mutex_t g_crypto_tbl_lock = PTHREAD_MUTEX_INITIALIZER;
#endif

static void crypto_tbl_lock(void) {
#ifdef _WIN32
    if (!g_crypto_tbl_init) {
        InitializeCriticalSection(&g_crypto_tbl_lock);
        g_crypto_tbl_init = true;
    }
    EnterCriticalSection(&g_crypto_tbl_lock);
#else
    pthread_mutex_lock(&g_crypto_tbl_lock);
#endif
}

static void crypto_tbl_unlock(void) {
#ifdef _WIN32
    LeaveCriticalSection(&g_crypto_tbl_lock);
#else
    pthread_mutex_unlock(&g_crypto_tbl_lock);
#endif
}

static cm_sock_crypto_t *crypto_slot_attach(cm_socket_t sock, const cm_crypto_ctx_t *ctx) {
    crypto_tbl_lock();
    cm_sock_crypto_t *slot = NULL;
    for (int i = 0; i < CM_CRYPTO_SLOTS; i++) {
        if (g_crypto_slots[i].in_use && g_crypto_slots[i].sock == sock) {
            slot = &g_crypto_slots[i];
            break;
        }
    }
    if (!slot) {
        for (int i = 0; i < CM_CRYPTO_SLOTS; i++) {
            if (!g_crypto_slots[i].in_use) {
                slot = &g_crypto_slots[i];
                break;
            }
        }
    }
    if (slot) {
        if (!slot->locks_init) {
#ifdef _WIN32
            InitializeCriticalSection(&slot->tx_lock);
            InitializeCriticalSection(&slot->rx_lock);
#else
            pthread_mutex_init(&slot->tx_lock, NULL);
            pthread_mutex_init(&slot->rx_lock, NULL);
#endif
            slot->locks_init = true;
        }
        slot->in_use = true;
        slot->sock = sock;
        slot->ctx = *ctx;
    }
    crypto_tbl_unlock();
    return slot;
}

static cm_sock_crypto_t *crypto_slot_find(cm_socket_t sock) {
    crypto_tbl_lock();
    cm_sock_crypto_t *slot = NULL;
    for (int i = 0; i < CM_CRYPTO_SLOTS; i++) {
        if (g_crypto_slots[i].in_use && g_crypto_slots[i].sock == sock) {
            slot = &g_crypto_slots[i];
            break;
        }
    }
    crypto_tbl_unlock();
    return slot;
}

static void crypto_slot_detach(cm_socket_t sock) {
    crypto_tbl_lock();
    for (int i = 0; i < CM_CRYPTO_SLOTS; i++) {
        if (g_crypto_slots[i].in_use && g_crypto_slots[i].sock == sock) {
            g_crypto_slots[i].in_use = false;
            g_crypto_slots[i].sock = CM_INVALID_SOCKET;
            memset(&g_crypto_slots[i].ctx, 0, sizeof(g_crypto_slots[i].ctx));
            break;
        }
    }
    crypto_tbl_unlock();
}

static void slot_lock_tx(cm_sock_crypto_t *s) {
#ifdef _WIN32
    EnterCriticalSection(&s->tx_lock);
#else
    pthread_mutex_lock(&s->tx_lock);
#endif
}

static void slot_unlock_tx(cm_sock_crypto_t *s) {
#ifdef _WIN32
    LeaveCriticalSection(&s->tx_lock);
#else
    pthread_mutex_unlock(&s->tx_lock);
#endif
}

static void slot_lock_rx(cm_sock_crypto_t *s) {
#ifdef _WIN32
    EnterCriticalSection(&s->rx_lock);
#else
    pthread_mutex_lock(&s->rx_lock);
#endif
}

static void slot_unlock_rx(cm_sock_crypto_t *s) {
#ifdef _WIN32
    LeaveCriticalSection(&s->rx_lock);
#else
    pthread_mutex_unlock(&s->rx_lock);
#endif
}

static void set_tcp_nodelay(cm_socket_t sock) {
    int flag = 1;
    int tos = 0xB8; /* DSCP EF / WMM AC_VO low-latency priority */
#ifdef _WIN32
    setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, (const char *)&flag, sizeof(flag));
    setsockopt(sock, IPPROTO_IP, IP_TOS, (const char *)&tos, sizeof(tos));
    setsockopt(sock, SOL_SOCKET, SO_KEEPALIVE, (const char *)&flag, sizeof(flag));
    struct tcp_keepalive ka;
    ka.onoff = 1;
    ka.keepalivetime = 5000;
    ka.keepaliveinterval = 2000;
    DWORD bytes = 0;
    WSAIoctl(sock, SIO_KEEPALIVE_VALS, &ka, sizeof(ka), NULL, 0, &bytes, NULL, NULL);
#else
    setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));
    setsockopt(sock, IPPROTO_IP, IP_TOS, &tos, sizeof(tos));
    setsockopt(sock, SOL_SOCKET, SO_KEEPALIVE, &flag, sizeof(flag));
#ifdef SO_NOSIGPIPE
    setsockopt(sock, SOL_SOCKET, SO_NOSIGPIPE, &flag, sizeof(flag));
#endif
#ifdef TCP_KEEPALIVE
    int idle = 5;
    setsockopt(sock, IPPROTO_TCP, TCP_KEEPALIVE, &idle, sizeof(idle));
#elif defined(TCP_KEEPIDLE)
    int idle = 5;
    setsockopt(sock, IPPROTO_TCP, TCP_KEEPIDLE, &idle, sizeof(idle));
#endif
#ifdef TCP_KEEPINTVL
    int intvl = 2;
    setsockopt(sock, IPPROTO_TCP, TCP_KEEPINTVL, &intvl, sizeof(intvl));
#endif
#ifdef TCP_KEEPCNT
    int cnt = 3;
    setsockopt(sock, IPPROTO_TCP, TCP_KEEPCNT, &cnt, sizeof(cnt));
#endif
#endif
}

bool cm_net_init(void) {
#ifdef _WIN32
    WSADATA wsa;
    return WSAStartup(MAKEWORD(2, 2), &wsa) == 0;
#else
    return true;
#endif
}

void cm_net_cleanup(void) {
#ifdef _WIN32
    WSACleanup();
#endif
}

cm_socket_t cm_tcp_listen(uint16_t port) {
    cm_socket_t sock = socket(AF_INET, SOCK_STREAM, 0);
    if (sock == CM_INVALID_SOCKET) {
        return CM_INVALID_SOCKET;
    }

    int reuse = 1;
#ifdef _WIN32
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (const char *)&reuse, sizeof(reuse));
#else
    setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#endif

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

    if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) != 0) {
        cm_tcp_close(sock);
        return CM_INVALID_SOCKET;
    }

    if (listen(sock, 4) != 0) {
        cm_tcp_close(sock);
        return CM_INVALID_SOCKET;
    }

    return sock;
}

cm_socket_t cm_tcp_accept(cm_socket_t listen_sock, char *peer_ip, size_t peer_ip_len) {
    struct sockaddr_in client_addr;
#ifdef _WIN32
    int addr_len = (int)sizeof(client_addr);
#else
    socklen_t addr_len = (socklen_t)sizeof(client_addr);
#endif
    cm_socket_t client = accept(listen_sock, (struct sockaddr *)&client_addr, &addr_len);
    if (client == CM_INVALID_SOCKET) {
        return CM_INVALID_SOCKET;
    }

    set_tcp_nodelay(client);

    if (peer_ip && peer_ip_len > 0) {
        if (!inet_ntop(AF_INET, &client_addr.sin_addr, peer_ip, (socklen_t)peer_ip_len)) {
            snprintf(peer_ip, peer_ip_len, "unknown");
        }
    }
    return client;
}

cm_socket_t cm_tcp_connect(const char *host, uint16_t port) {
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;

    char port_str[16];
    snprintf(port_str, sizeof(port_str), "%u", (unsigned)port);

    struct addrinfo *res = NULL;
    if (getaddrinfo(host, port_str, &hints, &res) != 0 || !res) {
        return CM_INVALID_SOCKET;
    }

    cm_socket_t sock = CM_INVALID_SOCKET;
    for (struct addrinfo *p = res; p != NULL; p = p->ai_next) {
        sock = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (sock == CM_INVALID_SOCKET) {
            continue;
        }
        if (connect(sock, p->ai_addr, (int)p->ai_addrlen) == 0) {
            set_tcp_nodelay(sock);
            break;
        }
        cm_tcp_close(sock);
        sock = CM_INVALID_SOCKET;
    }

    freeaddrinfo(res);
    return sock;
}

void cm_tcp_close(cm_socket_t sock) {
    if (sock == CM_INVALID_SOCKET) {
        return;
    }
    crypto_slot_detach(sock);
#ifdef _WIN32
    closesocket(sock);
#else
    close(sock);
#endif
}

bool cm_tcp_send_all(cm_socket_t sock, const void *buf, size_t len) {
    const uint8_t *ptr = (const uint8_t *)buf;
    size_t sent = 0;
    while (sent < len) {
#ifdef _WIN32
        int n = send(sock, (const char *)(ptr + sent), (int)(len - sent), 0);
#else
        ssize_t n = send(sock, ptr + sent, len - sent, 0);
#endif
        if (n <= 0) {
            return false;
        }
        sent += (size_t)n;
    }
    return true;
}

bool cm_tcp_recv_all(cm_socket_t sock, void *buf, size_t len) {
    uint8_t *ptr = (uint8_t *)buf;
    size_t recvd = 0;
    while (recvd < len) {
#ifdef _WIN32
        int n = recv(sock, (char *)(ptr + recvd), (int)(len - recvd), 0);
#else
        ssize_t n = recv(sock, ptr + recvd, len - recvd, 0);
#endif
        if (n <= 0) {
            return false;
        }
        recvd += (size_t)n;
    }
    return true;
}

bool cm_send_event(cm_socket_t sock, const cm_event_t *evt) {
    uint8_t plain[CM_PACKET_SIZE];
    cm_event_encode(evt, plain);

    cm_sock_crypto_t *slot = crypto_slot_find(sock);
    if (!slot || !slot->ctx.enabled) {
        return cm_tcp_send_all(sock, plain, sizeof(plain));
    }
    /* Avoid stalling OS mouse hook while a file is streaming on a background thread */
    if (evt->type == CM_EVT_MOUSE_MOVE && atomic_load(&slot->tx_streaming)) {
        return true;
    }

    uint8_t frame[CM_PACKET_SIZE + CM_MAC_LEN];
    slot_lock_tx(slot);
    bool ok = cm_crypto_seal(&slot->ctx, plain, CM_PACKET_SIZE, frame, frame + CM_PACKET_SIZE) &&
              cm_tcp_send_all(sock, frame, sizeof(frame));
    slot_unlock_tx(slot);
    return ok;
}

bool cm_recv_event(cm_socket_t sock, cm_event_t *evt) {
    cm_sock_crypto_t *slot = crypto_slot_find(sock);
    if (!slot || !slot->ctx.enabled) {
        uint8_t buf[CM_PACKET_SIZE];
        if (!cm_tcp_recv_all(sock, buf, sizeof(buf))) {
            return false;
        }
        cm_event_decode(buf, evt);
        return true;
    }

    uint8_t frame[CM_PACKET_SIZE + CM_MAC_LEN];
    uint8_t plain[CM_PACKET_SIZE];
    slot_lock_rx(slot);
    bool ok = cm_tcp_recv_all(sock, frame, sizeof(frame)) &&
              cm_crypto_open(&slot->ctx, frame, CM_PACKET_SIZE, frame + CM_PACKET_SIZE, plain);
    slot_unlock_rx(slot);
    if (!ok) return false;
    cm_event_decode(plain, evt);
    return true;
}

static void get_sanitized_hostname(char out[CM_CLIENT_NAME_LEN]) {
    memset(out, 0, CM_CLIENT_NAME_LEN);
    char raw[128] = { 0 };
    if (gethostname(raw, sizeof(raw) - 1) != 0) {
        snprintf(out, CM_CLIENT_NAME_LEN, "client");
        return;
    }
    /* Strip .local suffix if present */
    char *dot = strstr(raw, ".local");
    if (dot && dot[6] == '\0') *dot = '\0';

    size_t j = 0;
    for (size_t i = 0; raw[i] && j + 1 < CM_CLIENT_NAME_LEN; i++) {
        unsigned char c = (unsigned char)raw[i];
        if (c >= 0x20 && c <= 0x7E && c != ',' && c != '|' && c != '=') {
            out[j++] = (char)c;
        }
    }
    out[j] = '\0';
    if (j == 0) snprintf(out, CM_CLIENT_NAME_LEN, "client");
}

static bool compute_handshake_auth(const char *secret, const char *label,
                                   const uint8_t c_nonce[CM_NONCE_LEN],
                                   const uint8_t m_nonce[CM_NONCE_LEN],
                                   const char client_name[CM_CLIENT_NAME_LEN],
                                   uint8_t out[32]) {
    const uint8_t *psk = (const uint8_t *)(secret && secret[0] ? secret : "crossmouse");
    size_t psk_len = strlen((const char *)psk);
    uint8_t msg[16 + CM_NONCE_LEN * 2 + CM_CLIENT_NAME_LEN];
    size_t llen = strlen(label);
    memcpy(msg, label, llen);
    memcpy(msg + llen, c_nonce, CM_NONCE_LEN);
    memcpy(msg + llen + CM_NONCE_LEN, m_nonce, CM_NONCE_LEN);
    memcpy(msg + llen + CM_NONCE_LEN * 2, client_name, CM_CLIENT_NAME_LEN);
    return cm_crypto_hmac_sha256(psk, psk_len, msg, llen + CM_NONCE_LEN * 2 + CM_CLIENT_NAME_LEN, out);
}

bool cm_handshake_server(cm_socket_t sock, const char *secret,
                         char *out_client_name, size_t out_client_name_len,
                         bool *out_outdated_peer) {
    if (out_outdated_peer) *out_outdated_peer = false;
    /* 1. Receive client hello: magic[8] + client_nonce[16] + client_name[32] = 56 bytes */
    uint8_t hello[CM_MAGIC_LEN + CM_NONCE_LEN + CM_CLIENT_NAME_LEN];
    /* Read magic first so a 40-byte v1.3 CMOUSE01 client doesn't block waiting for 56 bytes */
    if (!cm_tcp_recv_all(sock, hello, CM_MAGIC_LEN)) {
        return false;
    }
    if (memcmp(hello, CM_MAGIC, CM_MAGIC_LEN) != 0) {
        if (memcmp(hello, "CMOUSE01", 8) == 0) {
            if (out_outdated_peer) *out_outdated_peer = true;
            fprintf(stderr, "[master] Client is on an older unencrypted version (<= v1.3). Please update Client to v1.4+.\n");
            fflush(stderr);
        }
        return false;
    }
    if (!cm_tcp_recv_all(sock, hello + CM_MAGIC_LEN, sizeof(hello) - CM_MAGIC_LEN)) {
        return false;
    }

    const uint8_t *c_nonce = hello + CM_MAGIC_LEN;
    char client_name[CM_CLIENT_NAME_LEN];
    memcpy(client_name, hello + CM_MAGIC_LEN + CM_NONCE_LEN, CM_CLIENT_NAME_LEN);
    client_name[CM_CLIENT_NAME_LEN - 1] = '\0';

    /* 2. Generate master_nonce and send server auth: master_nonce[16] + server_auth[32] */
    uint8_t m_nonce[CM_NONCE_LEN];
    uint8_t srv_reply[CM_NONCE_LEN + 32];
    if (!cm_crypto_random(m_nonce, CM_NONCE_LEN)) return false;
    memcpy(srv_reply, m_nonce, CM_NONCE_LEN);
    if (!compute_handshake_auth(secret, "CM2-AUTH-S", c_nonce, m_nonce, client_name, srv_reply + CM_NONCE_LEN)) {
        return false;
    }
    if (!cm_tcp_send_all(sock, srv_reply, sizeof(srv_reply))) {
        return false;
    }

    /* 3. Receive and verify client_auth[32] */
    uint8_t c_auth[32], expected_c_auth[32];
    if (!cm_tcp_recv_all(sock, c_auth, sizeof(c_auth))) {
        return false;
    }
    if (!compute_handshake_auth(secret, "CM2-AUTH-C", c_nonce, m_nonce, client_name, expected_c_auth)) {
        return false;
    }
    if (!cm_crypto_ct_equal(c_auth, expected_c_auth, 32)) {
        return false;
    }

    /* 4. Derive and attach AES-256-CTR + HMAC-SHA256 session keys */
    cm_crypto_ctx_t ctx;
    if (!cm_crypto_derive_session(&ctx, secret, c_nonce, m_nonce, true)) {
        return false;
    }
    if (!crypto_slot_attach(sock, &ctx)) {
        return false;
    }

    if (out_client_name && out_client_name_len > 0) {
        /* Sanitize received name */
        size_t j = 0;
        for (size_t i = 0; i < CM_CLIENT_NAME_LEN && client_name[i] && j + 1 < out_client_name_len; i++) {
            unsigned char c = (unsigned char)client_name[i];
            if (c >= 0x20 && c <= 0x7E && c != ',' && c != '|' && c != '=') {
                out_client_name[j++] = (char)c;
            }
        }
        out_client_name[j] = '\0';
    }
    return true;
}

bool cm_handshake_client(cm_socket_t sock, const char *secret,
                         bool *out_outdated_peer) {
    if (out_outdated_peer) *out_outdated_peer = false;
    /* 1. Send client hello: magic[8] + client_nonce[16] + client_name[32] */
    uint8_t c_nonce[CM_NONCE_LEN];
    char client_name[CM_CLIENT_NAME_LEN];
    if (!cm_crypto_random(c_nonce, CM_NONCE_LEN)) return false;
    get_sanitized_hostname(client_name);

    uint8_t hello[CM_MAGIC_LEN + CM_NONCE_LEN + CM_CLIENT_NAME_LEN];
    memcpy(hello, CM_MAGIC, CM_MAGIC_LEN);
    memcpy(hello + CM_MAGIC_LEN, c_nonce, CM_NONCE_LEN);
    memcpy(hello + CM_MAGIC_LEN + CM_NONCE_LEN, client_name, CM_CLIENT_NAME_LEN);
    if (!cm_tcp_send_all(sock, hello, sizeof(hello))) {
        return false;
    }

    /* 2. Receive and verify server_auth (48 bytes; an older v1.3 Master only sends 1 byte 0x00 and closes) */
    uint8_t srv_reply[CM_NONCE_LEN + 32];
    if (!cm_tcp_recv_all(sock, srv_reply, sizeof(srv_reply))) {
        if (out_outdated_peer) *out_outdated_peer = true;
        return false;
    }
    const uint8_t *m_nonce = srv_reply;
    const uint8_t *s_auth = srv_reply + CM_NONCE_LEN;

    uint8_t expected_s_auth[32];
    if (!compute_handshake_auth(secret, "CM2-AUTH-S", c_nonce, m_nonce, client_name, expected_s_auth)) {
        return false;
    }
    if (!cm_crypto_ct_equal(s_auth, expected_s_auth, 32)) {
        return false;
    }

    /* 3. Send client_auth[32] */
    uint8_t c_auth[32];
    if (!compute_handshake_auth(secret, "CM2-AUTH-C", c_nonce, m_nonce, client_name, c_auth)) {
        return false;
    }
    if (!cm_tcp_send_all(sock, c_auth, sizeof(c_auth))) {
        return false;
    }

    /* 4. Derive and attach AES-256-CTR + HMAC-SHA256 session keys */
    cm_crypto_ctx_t ctx;
    if (!cm_crypto_derive_session(&ctx, secret, c_nonce, m_nonce, false)) {
        return false;
    }
    return crypto_slot_attach(sock, &ctx) != NULL;
}

void cm_sleep_ms(uint32_t ms) {
#ifdef _WIN32
    Sleep(ms);
#else
    usleep(ms * 1000);
#endif
}

bool cm_net_get_local_ip(char *out_ip, size_t out_ip_len) {
    if (!out_ip || out_ip_len == 0) {
        return false;
    }

    cm_socket_t sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock != CM_INVALID_SOCKET) {
        struct sockaddr_in remote;
        memset(&remote, 0, sizeof(remote));
        remote.sin_family = AF_INET;
        remote.sin_port = htons(53);
        inet_pton(AF_INET, "8.8.8.8", &remote.sin_addr);

        if (connect(sock, (struct sockaddr *)&remote, sizeof(remote)) == 0) {
            struct sockaddr_in local_addr;
#ifdef _WIN32
            int addr_len = (int)sizeof(local_addr);
#else
            socklen_t addr_len = (socklen_t)sizeof(local_addr);
#endif
            if (getsockname(sock, (struct sockaddr *)&local_addr, &addr_len) == 0 &&
                local_addr.sin_addr.s_addr != htonl(INADDR_LOOPBACK) &&
                local_addr.sin_addr.s_addr != htonl(INADDR_ANY) &&
                inet_ntop(AF_INET, &local_addr.sin_addr, out_ip, (socklen_t)out_ip_len)) {
                cm_tcp_close(sock);
                return true;
            }
        }
        cm_tcp_close(sock);
    }

    char hostname[256];
    if (gethostname(hostname, sizeof(hostname)) == 0) {
        struct addrinfo hints;
        memset(&hints, 0, sizeof(hints));
        hints.ai_family = AF_INET;
        struct addrinfo *res = NULL;
        if (getaddrinfo(hostname, NULL, &hints, &res) == 0 && res) {
            for (struct addrinfo *p = res; p != NULL; p = p->ai_next) {
                struct sockaddr_in *addr = (struct sockaddr_in *)p->ai_addr;
                if (addr->sin_addr.s_addr != htonl(INADDR_LOOPBACK) &&
                    addr->sin_addr.s_addr != htonl(INADDR_ANY) &&
                    inet_ntop(AF_INET, &addr->sin_addr, out_ip, (socklen_t)out_ip_len)) {
                    freeaddrinfo(res);
                    return true;
                }
            }
            freeaddrinfo(res);
        }
    }

    return false;
}

bool cm_send_clipboard(cm_socket_t sock, const char *text, size_t len) {
    if (!text || len == 0 || len > CM_CLIPBOARD_MAX) {
        return false;
    }
    cm_event_t evt = {
        .type = CM_EVT_CLIPBOARD,
        .x = (int32_t)len
    };
    cm_sock_crypto_t *slot = crypto_slot_find(sock);
    if (!slot || !slot->ctx.enabled) {
        if (!cm_send_event(sock, &evt)) return false;
        return cm_tcp_send_all(sock, text, len);
    }

    uint8_t *cipher = (uint8_t *)malloc(len + CM_MAC_LEN);
    if (!cipher) return false;

    uint8_t evt_plain[CM_PACKET_SIZE];
    uint8_t evt_frame[CM_PACKET_SIZE + CM_MAC_LEN];
    cm_event_encode(&evt, evt_plain);

    slot_lock_tx(slot);
    bool ok = cm_crypto_seal(&slot->ctx, evt_plain, CM_PACKET_SIZE, evt_frame, evt_frame + CM_PACKET_SIZE) &&
              cm_tcp_send_all(sock, evt_frame, sizeof(evt_frame)) &&
              cm_crypto_seal(&slot->ctx, (const uint8_t *)text, len, cipher, cipher + len) &&
              cm_tcp_send_all(sock, cipher, len + CM_MAC_LEN);
    slot_unlock_tx(slot);

    free(cipher);
    return ok;
}

bool cm_recv_clipboard(cm_socket_t sock, uint32_t len, char **out_text) {
    if (out_text) {
        *out_text = NULL;
    }
    if (len == 0) {
        return true;
    }
    cm_sock_crypto_t *slot = crypto_slot_find(sock);
    bool enc = (slot && slot->ctx.enabled);

    if (len > CM_CLIPBOARD_MAX) {
        char drain[1024];
        uint32_t rem = len + (enc ? CM_MAC_LEN : 0);
        while (rem > 0) {
            uint32_t chunk = rem > sizeof(drain) ? (uint32_t)sizeof(drain) : rem;
            if (!cm_tcp_recv_all(sock, drain, chunk)) {
                return false;
            }
            rem -= chunk;
        }
        return !enc;
    }

    char *buf = (char *)malloc((size_t)len + 1);
    if (!buf) {
        return false;
    }

    if (!enc) {
        if (!cm_tcp_recv_all(sock, buf, len)) {
            free(buf);
            return false;
        }
    } else {
        uint8_t *cipher = (uint8_t *)malloc((size_t)len + CM_MAC_LEN);
        if (!cipher) {
            free(buf);
            return false;
        }
        slot_lock_rx(slot);
        bool ok = cm_tcp_recv_all(sock, cipher, (size_t)len + CM_MAC_LEN) &&
                  cm_crypto_open(&slot->ctx, cipher, len, cipher + len, (uint8_t *)buf);
        slot_unlock_rx(slot);
        free(cipher);
        if (!ok) {
            free(buf);
            return false;
        }
    }

    buf[len] = '\0';
    if (out_text) {
        *out_text = buf;
    } else {
        free(buf);
    }
    return true;
}

/* ---------------- Encrypted Chunked File Transfer ---------------- */

static FILE *open_utf8_file(const char *path_utf8, const char *mode) {
#ifdef _WIN32
    wchar_t wpath[1024];
    wchar_t wmode[8];
    if (MultiByteToWideChar(CP_UTF8, 0, path_utf8, -1, wpath, 1024) <= 0) return NULL;
    if (MultiByteToWideChar(CP_UTF8, 0, mode, -1, wmode, 8) <= 0) return NULL;
    return _wfopen(wpath, wmode);
#else
    return fopen(path_utf8, mode);
#endif
}

static void sanitize_filename(const char *in, size_t in_len, char *out, size_t out_len) {
    if (!out || out_len < 2) return;
    /* Take basename after last '/' or '\\' */
    size_t start = 0;
    for (size_t i = 0; i < in_len; i++) {
        if (in[i] == '/' || in[i] == '\\') start = i + 1;
    }
    size_t j = 0;
    for (size_t i = start; i < in_len && j + 1 < out_len; i++) {
        unsigned char c = (unsigned char)in[i];
        if (c < 0x20 || c == '/' || c == '\\' || c == ':' || c == '*' ||
            c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
            out[j++] = '_';
        } else {
            out[j++] = (char)c;
        }
    }
    out[j] = '\0';
    if (j == 0 || strcmp(out, ".") == 0 || strcmp(out, "..") == 0) {
        snprintf(out, out_len, "crossmouse_file.bin");
    }
}

typedef struct {
    cm_socket_t sock;
    char full_path[1024];
    char filename[256];
    uint32_t file_size;
} file_send_ctx_t;

#ifdef _WIN32
static DWORD WINAPI file_send_thread(LPVOID arg) {
#else
static void *file_send_thread(void *arg) {
#endif
    file_send_ctx_t *ctx = (file_send_ctx_t *)arg;
    cm_sock_crypto_t *slot = crypto_slot_find(ctx->sock);
    if (!slot || !slot->ctx.enabled) {
        free(ctx);
        return 0;
    }

    FILE *fp = open_utf8_file(ctx->full_path, "rb");
    if (!fp) {
        free(ctx);
        return 0;
    }

    uint8_t *plain = (uint8_t *)malloc(CM_FILE_CHUNK_SIZE);
    uint8_t *cipher = (uint8_t *)malloc(CM_FILE_CHUNK_SIZE + CM_MAC_LEN);
    if (!plain || !cipher) {
        free(plain);
        free(cipher);
        fclose(fp);
        free(ctx);
        return 0;
    }

    uint16_t name_len = (uint16_t)strlen(ctx->filename);
    if (name_len == 0) name_len = 1;
    if (name_len > 255) name_len = 255;

    cm_event_t evt = {
        .type = CM_EVT_CLIPBOARD_FILE,
        .code = name_len,
        .x = (int32_t)ctx->file_size
    };
    uint8_t evt_plain[CM_PACKET_SIZE];
    uint8_t evt_frame[CM_PACKET_SIZE + CM_MAC_LEN];
    cm_event_encode(&evt, evt_plain);

    uint8_t name_frame[256 + CM_MAC_LEN];

    printf("[file] Sending %s (%.1f MB)...\n",
           ctx->filename, (double)ctx->file_size / (1024.0 * 1024.0));
    fflush(stdout);

    slot_lock_tx(slot);
    atomic_store(&slot->tx_streaming, true);

    bool ok = cm_crypto_seal(&slot->ctx, evt_plain, CM_PACKET_SIZE, evt_frame, evt_frame + CM_PACKET_SIZE) &&
              cm_tcp_send_all(ctx->sock, evt_frame, sizeof(evt_frame)) &&
              cm_crypto_seal(&slot->ctx, (const uint8_t *)ctx->filename, name_len, name_frame, name_frame + name_len) &&
              cm_tcp_send_all(ctx->sock, name_frame, (size_t)name_len + CM_MAC_LEN);

    uint32_t sent = 0;
    int last_pct = -1;
    while (ok && sent < ctx->file_size) {
        uint32_t want = ctx->file_size - sent;
        if (want > CM_FILE_CHUNK_SIZE) want = CM_FILE_CHUNK_SIZE;
        size_t got = fread(plain, 1, want, fp);
        if (got != want) {
            ok = false;
            break;
        }
        ok = cm_crypto_seal(&slot->ctx, plain, want, cipher, cipher + want) &&
             cm_tcp_send_all(ctx->sock, cipher, (size_t)want + CM_MAC_LEN);
        sent += want;

        int pct = (ctx->file_size > 0) ? (int)(((uint64_t)sent * 100) / ctx->file_size) : 100;
        if (pct >= last_pct + 5 || pct == 100) {
            last_pct = pct;
            char st[160];
            snprintf(st, sizeof(st), "Sending %.48s (%d%%)", ctx->filename, pct);
            cm_app_set_transfer_status(st);
        }
    }

    atomic_store(&slot->tx_streaming, false);
    slot_unlock_tx(slot);
    cm_app_set_transfer_status(NULL);

    if (ok) {
        printf("[file] Sent %s\n", ctx->filename);
    } else {
        fprintf(stderr, "[file] Failed to send %s\n", ctx->filename);
    }
    fflush(stdout);

    free(plain);
    free(cipher);
    fclose(fp);
    free(ctx);
    return 0;
}

bool cm_send_clipboard_file_async(cm_socket_t sock, const char *full_path_utf8,
                                  const char *filename_utf8, uint32_t file_size) {
    int max_mb = cm_app_get_max_file_mb();
    if (max_mb <= 0 || !full_path_utf8 || !filename_utf8 || file_size == 0) return false;
    uint64_t max_bytes = (uint64_t)max_mb * 1024ULL * 1024ULL;
    if ((uint64_t)file_size > max_bytes) return false;

    cm_sock_crypto_t *slot = crypto_slot_find(sock);
    if (!slot || !slot->ctx.enabled || atomic_load(&slot->tx_streaming)) return false;

    file_send_ctx_t *ctx = (file_send_ctx_t *)calloc(1, sizeof(file_send_ctx_t));
    if (!ctx) return false;
    ctx->sock = sock;
    ctx->file_size = file_size;
    snprintf(ctx->full_path, sizeof(ctx->full_path), "%s", full_path_utf8);
    sanitize_filename(filename_utf8, strlen(filename_utf8), ctx->filename, sizeof(ctx->filename));

#ifdef _WIN32
    HANDLE h = CreateThread(NULL, 0, file_send_thread, ctx, 0, NULL);
    if (h) {
        CloseHandle(h);
        return true;
    }
#else
    pthread_t tid;
    if (pthread_create(&tid, NULL, file_send_thread, ctx) == 0) {
        pthread_detach(tid);
        return true;
    }
#endif
    free(ctx);
    return false;
}

bool cm_recv_clipboard_file(cm_socket_t sock, uint16_t name_len, uint32_t file_size,
                            const char *cache_dir_utf8,
                            char *out_saved_path_utf8, size_t out_len) {
    if (out_saved_path_utf8 && out_len > 0) out_saved_path_utf8[0] = '\0';
    cm_sock_crypto_t *slot = crypto_slot_find(sock);
    if (!slot || !slot->ctx.enabled || name_len == 0 || name_len > 255) return false;

    uint64_t abs_max = (uint64_t)CM_FILE_ABS_MAX_MB * 1024ULL * 1024ULL;
    if ((uint64_t)file_size > abs_max) return false;

    uint8_t name_cipher[256 + CM_MAC_LEN];
    char raw_name[256];
    slot_lock_rx(slot);
    bool ok = cm_tcp_recv_all(sock, name_cipher, (size_t)name_len + CM_MAC_LEN) &&
              cm_crypto_open(&slot->ctx, name_cipher, name_len, name_cipher + name_len, (uint8_t *)raw_name);
    if (!ok) {
        slot_unlock_rx(slot);
        return false;
    }
    raw_name[name_len] = '\0';

    char safe_name[256];
    sanitize_filename(raw_name, name_len, safe_name, sizeof(safe_name));

    char dest_path[1024];
#ifdef _WIN32
    snprintf(dest_path, sizeof(dest_path), "%s\\%s", cache_dir_utf8, safe_name);
#else
    snprintf(dest_path, sizeof(dest_path), "%s/%s", cache_dir_utf8, safe_name);
#endif

    FILE *fp = open_utf8_file(dest_path, "wb");
    uint8_t *cipher = (uint8_t *)malloc(CM_FILE_CHUNK_SIZE + CM_MAC_LEN);
    uint8_t *plain = (uint8_t *)malloc(CM_FILE_CHUNK_SIZE);
    if (!cipher || !plain) {
        if (fp) fclose(fp);
        free(cipher);
        free(plain);
        slot_unlock_rx(slot);
        return false;
    }

    printf("[file] Receiving %s (%.1f MB)...\n",
           safe_name, (double)file_size / (1024.0 * 1024.0));
    fflush(stdout);

    uint32_t recvd = 0;
    int last_pct = -1;
    while (ok && recvd < file_size) {
        uint32_t want = file_size - recvd;
        if (want > CM_FILE_CHUNK_SIZE) want = CM_FILE_CHUNK_SIZE;
        ok = cm_tcp_recv_all(sock, cipher, (size_t)want + CM_MAC_LEN) &&
             cm_crypto_open(&slot->ctx, cipher, want, cipher + want, plain);
        if (ok && fp) {
            if (fwrite(plain, 1, want, fp) != want) {
                fclose(fp);
                fp = NULL;
            }
        }
        recvd += want;

        int pct = (file_size > 0) ? (int)(((uint64_t)recvd * 100) / file_size) : 100;
        if (pct >= last_pct + 5 || pct == 100) {
            last_pct = pct;
            char st[160];
            snprintf(st, sizeof(st), "Receiving %.48s (%d%%)", safe_name, pct);
            cm_app_set_transfer_status(st);
        }
    }

    slot_unlock_rx(slot);
    cm_app_set_transfer_status(NULL);
    free(cipher);
    free(plain);

    if (fp) {
        fclose(fp);
        if (ok) {
            printf("[file] Received %s -> ready to paste\n", safe_name);
            fflush(stdout);
            if (out_saved_path_utf8 && out_len > 0) {
                snprintf(out_saved_path_utf8, out_len, "%s", dest_path);
            }
            return true;
        }
    }
    return false;
}

#ifdef _WIN32
static DWORD WINAPI discover_responder_thread(LPVOID arg) {
#else
static void *discover_responder_thread(void *arg) {
#endif
    uint16_t port = (uint16_t)(uintptr_t)arg;
    cm_socket_t sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock != CM_INVALID_SOCKET) {
        int reuse = 1;
#ifdef _WIN32
        setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, (const char *)&reuse, sizeof(reuse));
#else
        setsockopt(sock, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse));
#endif
        struct sockaddr_in addr;
        memset(&addr, 0, sizeof(addr));
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = htonl(INADDR_ANY);
        addr.sin_port = htons(port);

        if (bind(sock, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
            for (;;) {
                char buf[64];
                struct sockaddr_in src;
#ifdef _WIN32
                int slen = (int)sizeof(src);
#else
                socklen_t slen = (socklen_t)sizeof(src);
#endif
                int n = (int)recvfrom(sock, buf, sizeof(buf) - 1, 0,
                                      (struct sockaddr *)&src, &slen);
                if (n <= 0) {
                    continue;
                }
                buf[n] = '\0';
                if (strcmp(buf, CM_DISCOVER_MAGIC) == 0) {
                    sendto(sock, CM_DISCOVER_REPLY, (int)strlen(CM_DISCOVER_REPLY), 0,
                           (struct sockaddr *)&src, slen);
                }
            }
        }
        cm_tcp_close(sock);
    }
    return 0;
}

void cm_discover_responder_start(uint16_t port) {
#ifdef _WIN32
    HANDLE h = CreateThread(NULL, 0, discover_responder_thread, (LPVOID)(uintptr_t)port, 0, NULL);
    if (h) {
        CloseHandle(h);
    }
#else
    pthread_t tid;
    if (pthread_create(&tid, NULL, discover_responder_thread, (void *)(uintptr_t)port) == 0) {
        pthread_detach(tid);
    }
#endif
}

bool cm_discover_master(uint16_t port, char *out_ip, size_t out_ip_len, uint32_t timeout_ms) {
    if (!out_ip || out_ip_len == 0) {
        return false;
    }
    cm_socket_t sock = socket(AF_INET, SOCK_DGRAM, 0);
    if (sock == CM_INVALID_SOCKET) {
        return false;
    }

    int bcast = 1;
#ifdef _WIN32
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, (const char *)&bcast, sizeof(bcast));
#else
    setsockopt(sock, SOL_SOCKET, SO_BROADCAST, &bcast, sizeof(bcast));
#endif

    struct sockaddr_in dst;
    memset(&dst, 0, sizeof(dst));
    dst.sin_family = AF_INET;
    dst.sin_port = htons(port);
    dst.sin_addr.s_addr = htonl(INADDR_BROADCAST);

    sendto(sock, CM_DISCOVER_MAGIC, (int)strlen(CM_DISCOVER_MAGIC), 0,
           (struct sockaddr *)&dst, (int)sizeof(dst));

    fd_set rfds;
    FD_ZERO(&rfds);
    FD_SET(sock, &rfds);
    struct timeval tv;
    tv.tv_sec = (long)(timeout_ms / 1000);
    tv.tv_usec = (long)((timeout_ms % 1000) * 1000);

#ifdef _WIN32
    int sel = select(0, &rfds, NULL, NULL, &tv);
#else
    int sel = select(sock + 1, &rfds, NULL, NULL, &tv);
#endif
    bool found = false;
    if (sel > 0 && FD_ISSET(sock, &rfds)) {
        char buf[64];
        struct sockaddr_in src;
#ifdef _WIN32
        int slen = (int)sizeof(src);
#else
        socklen_t slen = (socklen_t)sizeof(src);
#endif
        int n = (int)recvfrom(sock, buf, sizeof(buf) - 1, 0,
                              (struct sockaddr *)&src, &slen);
        if (n > 0) {
            buf[n] = '\0';
            if (strcmp(buf, CM_DISCOVER_REPLY) == 0 &&
                inet_ntop(AF_INET, &src.sin_addr, out_ip, (socklen_t)out_ip_len)) {
                found = true;
            }
        }
    }

    cm_tcp_close(sock);
    return found;
}
