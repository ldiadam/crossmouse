#ifndef CROSSMOUSE_NET_H
#define CROSSMOUSE_NET_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "protocol.h"

#ifdef _WIN32
#include <winsock2.h>
typedef SOCKET cm_socket_t;
#define CM_INVALID_SOCKET INVALID_SOCKET
#else
typedef int cm_socket_t;
#define CM_INVALID_SOCKET (-1)
#endif

bool cm_net_init(void);
void cm_net_cleanup(void);
bool cm_net_get_local_ip(char *out_ip, size_t out_ip_len);

cm_socket_t cm_tcp_listen(uint16_t port);
cm_socket_t cm_tcp_accept(cm_socket_t listen_sock, char *peer_ip, size_t peer_ip_len);
cm_socket_t cm_tcp_connect(const char *host, uint16_t port);
void cm_tcp_close(cm_socket_t sock);

bool cm_tcp_send_all(cm_socket_t sock, const void *buf, size_t len);
bool cm_tcp_recv_all(cm_socket_t sock, void *buf, size_t len);

bool cm_send_event(cm_socket_t sock, const cm_event_t *evt);
bool cm_recv_event(cm_socket_t sock, cm_event_t *evt);
bool cm_send_clipboard(cm_socket_t sock, const char *text, size_t len);
bool cm_recv_clipboard(cm_socket_t sock, uint32_t len, char **out_text);
bool cm_send_clipboard_file_async(cm_socket_t sock, const char *full_path_utf8,
                                  const char *filename_utf8, uint32_t file_size);
bool cm_recv_clipboard_file(cm_socket_t sock, uint16_t name_len, uint32_t file_size,
                            const char *cache_dir_utf8,
                            char *out_saved_path_utf8, size_t out_len);

void cm_discover_responder_start(uint16_t port);
bool cm_discover_master(uint16_t port, char *out_ip, size_t out_ip_len, uint32_t timeout_ms);

bool cm_handshake_server(cm_socket_t sock, const char *secret,
                         char *out_client_name, size_t out_client_name_len,
                         bool *out_outdated_peer);
bool cm_handshake_client(cm_socket_t sock, const char *secret,
                         bool *out_outdated_peer);

void cm_sleep_ms(uint32_t ms);

#endif /* CROSSMOUSE_NET_H */
