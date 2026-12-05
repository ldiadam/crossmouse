#include "net.h"

#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

static void set_tcp_nodelay(cm_socket_t sock) {
    int flag = 1;
#ifdef _WIN32
    setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, (const char *)&flag, sizeof(flag));
#else
    setsockopt(sock, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag));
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
    uint8_t buf[CM_PACKET_SIZE];
    cm_event_encode(evt, buf);
    return cm_tcp_send_all(sock, buf, sizeof(buf));
}

bool cm_recv_event(cm_socket_t sock, cm_event_t *evt) {
    uint8_t buf[CM_PACKET_SIZE];
    if (!cm_tcp_recv_all(sock, buf, sizeof(buf))) {
        return false;
    }
    cm_event_decode(buf, evt);
    return true;
}

static void build_handshake_packet(const char *secret, uint8_t out[CM_HANDSHAKE_SIZE]) {
    memset(out, 0, CM_HANDSHAKE_SIZE);
    memcpy(out, CM_MAGIC, CM_MAGIC_LEN);
    if (secret) {
        size_t slen = strlen(secret);
        if (slen > CM_SECRET_MAX) {
            slen = CM_SECRET_MAX;
        }
        memcpy(out + CM_MAGIC_LEN, secret, slen);
    }
}

bool cm_handshake_server(cm_socket_t sock, const char *secret) {
    uint8_t expected[CM_HANDSHAKE_SIZE];
    uint8_t actual[CM_HANDSHAKE_SIZE];
    build_handshake_packet(secret, expected);

    if (!cm_tcp_recv_all(sock, actual, sizeof(actual))) {
        return false;
    }

    uint8_t ack = (memcmp(expected, actual, sizeof(expected)) == 0) ? 1 : 0;
    if (!cm_tcp_send_all(sock, &ack, 1)) {
        return false;
    }
    return ack == 1;
}

bool cm_handshake_client(cm_socket_t sock, const char *secret) {
    uint8_t pkt[CM_HANDSHAKE_SIZE];
    build_handshake_packet(secret, pkt);

    if (!cm_tcp_send_all(sock, pkt, sizeof(pkt))) {
        return false;
    }

    uint8_t ack = 0;
    if (!cm_tcp_recv_all(sock, &ack, 1)) {
        return false;
    }
    return ack == 1;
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
