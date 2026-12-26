/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#ifdef __APPLE__
#define _DARWIN_C_SOURCE
#endif
#endif

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET aow_sock_t;
typedef int addr_len_t;
#define AOW_INVALID_SOCK INVALID_SOCKET
#define socket_error WSAGetLastError()
#define socket_close closesocket
#define INTERRUPTED WSAEINTR
#define IN_PROGRESS WSAEINPROGRESS
#define IS_CONNECTED WSAEISCONN
#else
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <fcntl.h>
#include <unistd.h>
#include <errno.h>
typedef int aow_sock_t;
typedef socklen_t addr_len_t;
#define AOW_INVALID_SOCK (-1)
#define socket_error errno
#define socket_close close
#define INTERRUPTED EINTR
#define IN_PROGRESS EINPROGRESS
#define IS_CONNECTED EISCONN
#endif

#include "aow_net.h"
#include <limits.h>
#include <string.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

static unsigned net_refs;

bool aow_net_global_init(void)
{
    if (net_refs == UINT_MAX)
        return false;
#ifdef _WIN32
    WSADATA data;
    if (!net_refs && WSAStartup(MAKEWORD(2, 2), &data) != 0)
        return false;
#endif
    ++net_refs;
    return true;
}

void aow_net_global_shutdown(void)
{
    if (!net_refs)
        return;
    --net_refs;
#ifdef _WIN32
    if (!net_refs)
        WSACleanup();
#endif
}

static bool would_block(int error)
{
#ifdef _WIN32
    return error == WSAEWOULDBLOCK;
#else
    return error == EAGAIN || error == EWOULDBLOCK;
#endif
}

static bool nonblocking(aow_sock_t fd)
{
#ifdef _WIN32
    u_long enabled = 1;
    return ioctlsocket(fd, (long)FIONBIO, &enabled) == 0;
#else
    if (fd < 0 || fd >= FD_SETSIZE)
        return false;
    int flags = fcntl(fd, F_GETFL, 0);
    return flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
#endif
}

static bool enable_option(aow_sock_t fd, int level, int option)
{
    int enabled = 1;
    return setsockopt(fd, level, option, (const char *)&enabled, sizeof(enabled)) == 0;
}

static bool stream_setup(aow_sock_t fd)
{
#ifdef SO_NOSIGPIPE
    if (!enable_option(fd, SOL_SOCKET, SO_NOSIGPIPE))
        return false;
#endif
    return nonblocking(fd) && enable_option(fd, IPPROTO_TCP, TCP_NODELAY);
}

bool aow_lan_parse_endpoint(const char *endpoint, char ip[AOW_LAN_IPV4_SIZE], uint16_t *port)
{
    if (!endpoint || !ip || !port)
        return false;
    const char *colon = strchr(endpoint, ':');
    if (!colon || colon == endpoint || colon - endpoint >= AOW_LAN_IPV4_SIZE)
        return false;
    char address[AOW_LAN_IPV4_SIZE] = {0};
    struct in_addr parsed;
    memcpy(address, endpoint, (size_t)(colon - endpoint));
    if (inet_pton(AF_INET, address, &parsed) != 1)
        return false;
    unsigned value = 0;
    for (const char *p = colon + 1; *p; ++p) {
        if (*p < '0' || *p > '9')
            return false;
        value = value * 10u + (unsigned)(*p - '0');
        if (value > UINT16_MAX)
            return false;
    }
    if (!value)
        return false;
    memcpy(ip, address, sizeof(address));
    *port = (uint16_t)value;
    return true;
}

static bool destination(struct sockaddr_in *addr, const char *ip, uint16_t port)
{
    memset(addr, 0, sizeof(*addr));
    addr->sin_family = AF_INET;
    addr->sin_port = htons(port);
    addr->sin_addr.s_addr = htonl(INADDR_BROADCAST);
    return !ip || inet_pton(AF_INET, ip, &addr->sin_addr) == 1;
}

static aow_sock_t bound_socket(int type, uint16_t port, uint16_t *bound)
{
    struct sockaddr_in addr = {0};
    addr_len_t len = sizeof(addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);
    aow_sock_t fd = socket(AF_INET, type, 0);
    if (fd == AOW_INVALID_SOCK)
        return fd;
    if (!nonblocking(fd) || !enable_option(fd, SOL_SOCKET, SO_REUSEADDR) ||
        (type == SOCK_DGRAM && !enable_option(fd, SOL_SOCKET, SO_BROADCAST)) ||
        bind(fd, (const struct sockaddr *)&addr, sizeof(addr)) != 0 ||
        getsockname(fd, (struct sockaddr *)&addr, &len) != 0) {
        socket_close(fd);
        return AOW_INVALID_SOCK;
    }
    *bound = ntohs(addr.sin_port);
    return fd;
}

static uint16_t get16(const uint8_t *p)
{
    return (uint16_t)(p[0] | ((unsigned)p[1] << 8));
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)get16(p) | ((uint32_t)get16(p + 2) << 16);
}

static void put16(uint8_t *p, uint16_t value)
{
    p[0] = (uint8_t)value;
    p[1] = (uint8_t)(value >> 8);
}

static void put32(uint8_t *p, uint32_t value)
{
    put16(p, (uint16_t)value);
    put16(p + 2, (uint16_t)(value >> 16));
}

enum { ANNOUNCE_SIZE = 160, PROBE_SIZE = 12 };

struct aow_lan_discovery_host {
    aow_sock_t fd;
    uint16_t port;
    struct sockaddr_in target;
    uint8_t packet[ANNOUNCE_SIZE];
};

struct aow_lan_discovery_client {
    aow_sock_t fd;
    uint16_t port;
    uint64_t ttl_ms;
    size_t count;
    aow_lan_discovered_t entries[AOW_LAN_MAX_DISCOVERED];
};

static bool valid_announcement(const aow_lan_announcement_t *a)
{
    return a && a->tcp_port && a->player_count && a->player_count <= a->max_players &&
           a->max_players <= AOW_MP_MAX_PLAYERS &&
           (a->turn_mode == AOW_TURN_CLASSIC || a->turn_mode == AOW_TURN_SIMULTANEOUS) &&
           memchr(a->game_name, 0, sizeof(a->game_name)) &&
           memchr(a->map_name, 0, sizeof(a->map_name));
}

bool aow_lan_discovery_host_set_announcement(aow_lan_discovery_host_t *host,
                                              const aow_lan_announcement_t *announcement)
{
    if (!host || !valid_announcement(announcement))
        return false;
    uint8_t *p = host->packet;
    memset(p, 0, ANNOUNCE_SIZE);
    memcpy(p, "AOWD", 4);
    put16(p + 4, AOW_LAN_VERSION);
    put16(p + 6, announcement->tcp_port);
    p[8] = announcement->player_count;
    p[9] = announcement->max_players;
    p[10] = (uint8_t)announcement->turn_mode;
    memcpy(p + 12, announcement->session_id, AOW_MP_SESSION_ID_SIZE);
    memcpy(p + 28, announcement->game_name, strlen(announcement->game_name));
    memcpy(p + 92, announcement->map_name, strlen(announcement->map_name));
    put32(p + 156, aow_crc32(p, 156));
    return true;
}

aow_lan_discovery_host_t *aow_lan_discovery_host_open(
    uint16_t bind_port, const char *target_ip, uint16_t target_port,
    const aow_lan_announcement_t *announcement)
{
    aow_lan_discovery_host_t *host = aow_malloc(sizeof(*host));
    if (!aow_lan_discovery_host_set_announcement(host, announcement) ||
        !destination(&host->target, target_ip, target_port ? target_port : AOW_LAN_DEFAULT_UDP_PORT)) {
        aow_free(host);
        return NULL;
    }
    host->fd = bound_socket(SOCK_DGRAM, bind_port, &host->port);
    if (host->fd == AOW_INVALID_SOCK) {
        aow_free(host);
        return NULL;
    }
    return host;
}

void aow_lan_discovery_host_close(aow_lan_discovery_host_t *host)
{
    if (host) {
        socket_close(host->fd);
        aow_free(host);
    }
}

uint16_t aow_lan_discovery_host_bound_port(const aow_lan_discovery_host_t *host)
{
    return host ? host->port : 0;
}

static bool datagram_send(aow_sock_t fd, const struct sockaddr_in *addr,
                          const uint8_t *packet, int len)
{
    for (;;) {
#ifdef _WIN32
        int sent = sendto(fd, (const char *)packet, len, 0,
                          (const struct sockaddr *)addr, sizeof(*addr));
#else
        ssize_t sent = sendto(fd, packet, (size_t)len, 0,
                              (const struct sockaddr *)addr, sizeof(*addr));
#endif
        if (sent >= 0 || socket_error != INTERRUPTED)
            return sent == len;
    }
}

/* One extra byte distinguishes an oversized datagram from an exact fit. */
static int datagram_read(aow_sock_t fd, struct sockaddr_in *source, uint8_t *packet, int size)
{
    for (;;) {
        addr_len_t len = sizeof(*source);
#ifdef _WIN32
        int n = recvfrom(fd, (char *)packet, size + 1, 0, (struct sockaddr *)source, &len);
#else
        int n = (int)recvfrom(fd, packet, (size_t)size + 1, 0, (struct sockaddr *)source, &len);
#endif
        if (n >= 0) {
            if (n == size && get16(packet + 4) == AOW_LAN_VERSION &&
                get32(packet + size - 4) == aow_crc32(packet, (size_t)size - 4))
                return 1;
            continue;
        }
        int error = socket_error;
#ifdef _WIN32
        if (error == WSAEMSGSIZE || error == WSAECONNRESET)
            continue;
#endif
        if (error != INTERRUPTED)
            return would_block(error) ? 0 : -1;
    }
}

bool aow_lan_discovery_host_announce(aow_lan_discovery_host_t *host)
{
    return host && datagram_send(host->fd, &host->target, host->packet, ANNOUNCE_SIZE);
}

bool aow_lan_discovery_host_poll(aow_lan_discovery_host_t *host)
{
    if (!host)
        return false;
    struct sockaddr_in source;
    uint8_t packet[PROBE_SIZE + 1];
    int result;
    bool ok = true;
    while ((result = datagram_read(host->fd, &source, packet, PROBE_SIZE)) > 0) {
        if (!memcmp(packet, "AOWQ", 4) && !get16(packet + 6) &&
            !datagram_send(host->fd, &source, host->packet, ANNOUNCE_SIZE))
            ok = false;
    }
    return ok && result == 0;
}

aow_lan_discovery_client_t *aow_lan_discovery_client_open(uint16_t bind_port, uint64_t ttl_ms)
{
    aow_lan_discovery_client_t *client = aow_calloc(1, sizeof(*client));
    if (!client)
        return NULL;
    client->fd = bound_socket(SOCK_DGRAM, bind_port, &client->port);
    if (client->fd == AOW_INVALID_SOCK) {
        aow_free(client);
        return NULL;
    }
    client->ttl_ms = ttl_ms;
    return client;
}

void aow_lan_discovery_client_close(aow_lan_discovery_client_t *client)
{
    if (client) {
        socket_close(client->fd);
        aow_free(client);
    }
}

uint16_t aow_lan_discovery_client_bound_port(const aow_lan_discovery_client_t *client)
{
    return client ? client->port : 0;
}

bool aow_lan_discovery_client_probe(aow_lan_discovery_client_t *client,
                                    const char *target_ip, uint16_t target_port)
{
    struct sockaddr_in target;
    uint8_t packet[PROBE_SIZE] = { 'A', 'O', 'W', 'Q' };
    if (!client || !destination(&target, target_ip, target_port ? target_port : AOW_LAN_DEFAULT_UDP_PORT))
        return false;
    put16(packet + 4, AOW_LAN_VERSION);
    put32(packet + 8, aow_crc32(packet, 8));
    return datagram_send(client->fd, &target, packet, PROBE_SIZE);
}

bool aow_lan_discovery_client_poll(aow_lan_discovery_client_t *client, uint64_t now_ms)
{
    if (!client)
        return false;
    size_t kept = 0;
    for (size_t i = 0; i < client->count; ++i) {
        uint64_t seen = client->entries[i].last_seen_ms;
        if (client->ttl_ms && now_ms >= seen && now_ms - seen > client->ttl_ms)
            continue;
        client->entries[kept++] = client->entries[i];
    }
    client->count = kept;

    struct sockaddr_in source;
    uint8_t p[ANNOUNCE_SIZE + 1];
    int result;
    while ((result = datagram_read(client->fd, &source, p, ANNOUNCE_SIZE)) > 0) {
        if (memcmp(p, "AOWD", 4) || p[11])
            continue;
        aow_lan_discovered_t entry = {0};
        aow_lan_announcement_t *a = &entry.announcement;
        a->tcp_port = get16(p + 6);
        a->player_count = p[8];
        a->max_players = p[9];
        a->turn_mode = (aow_turn_mode_t)p[10];
        memcpy(a->session_id, p + 12, sizeof(a->session_id));
        memcpy(a->game_name, p + 28, sizeof(a->game_name));
        memcpy(a->map_name, p + 92, sizeof(a->map_name));
        if (!valid_announcement(a) ||
            !inet_ntop(AF_INET, &source.sin_addr, entry.ip, sizeof(entry.ip)))
            continue;
        entry.last_seen_ms = now_ms;
        size_t i = 0;
        while (i < client->count && memcmp(client->entries[i].announcement.session_id,
                                            a->session_id, sizeof(a->session_id)))
            ++i;
        if (i == AOW_LAN_MAX_DISCOVERED)
            continue;
        client->entries[i] = entry;
        if (i == client->count)
            ++client->count;
    }
    return result == 0;
}

const aow_lan_discovered_t *aow_lan_discovery_client_hosts(
    const aow_lan_discovery_client_t *client, size_t *count)
{
    if (count)
        *count = client ? client->count : 0;
    return client ? client->entries : NULL;
}

#define QUEUE_BYTES (16u * 1024u * 1024u)
#define RX_LIMIT 256u
#define HEADER_SIZE AOW_LAN_FRAME_HEADER_SIZE

typedef struct {
    aow_lan_frame_t frame;
    uint32_t peer;
} received_t;

typedef struct {
    received_t entries[RX_LIMIT];
    size_t head, count, bytes;
} inbox_t;

typedef struct {
    aow_sock_t fd;
    aow_lan_connection_state_t state;
    uint32_t id;
    uint8_t header[HEADER_SIZE];
    aow_lan_frame_t partial;
    size_t received;
    uint8_t *tx;
    size_t offset, end, capacity;
} aow_lan_conn_t;

struct aow_lan_host {
    aow_sock_t listener;
    uint16_t port;
    uint32_t last_id;
    aow_lan_conn_t slots[AOW_LAN_MAX_REMOTE_PEERS];
    inbox_t inbox;
};

struct aow_lan_client {
    aow_lan_conn_t conn;
    inbox_t inbox;
};

void aow_lan_frame_free(aow_lan_frame_t *frame)
{
    if (frame) {
        aow_free(frame->payload);
        *frame = (aow_lan_frame_t){0};
    }
}

static bool dequeue(inbox_t *inbox, uint32_t *peer, aow_lan_frame_t *frame)
{
    if (!inbox->count || !frame)
        return false;
    received_t *entry = &inbox->entries[inbox->head];
    if (peer)
        *peer = entry->peer;
    *frame = entry->frame;
    inbox->bytes -= frame->payload_len;
    inbox->head = (inbox->head + 1) % RX_LIMIT;
    --inbox->count;
    return true;
}

static void clear_inbox(inbox_t *inbox)
{
    aow_lan_frame_t frame;
    while (dequeue(inbox, NULL, &frame))
        aow_lan_frame_free(&frame);
}

static void disconnect_stream(aow_lan_conn_t *conn)
{
    if (conn->fd != AOW_INVALID_SOCK)
        socket_close(conn->fd);
    aow_lan_frame_free(&conn->partial);
    aow_free(conn->tx);
    *conn = (aow_lan_conn_t){ .fd = AOW_INVALID_SOCK, .state = AOW_LAN_DISCONNECTED };
}

static uint32_t frame_crc(const uint8_t *header, const aow_lan_frame_t *frame)
{
    uint32_t state = aow_crc32_update(aow_crc32_init(), header, 20);
    if (frame->payload_len)
        state = aow_crc32_update(state, frame->payload, frame->payload_len);
    return aow_crc32_final(state);
}

static bool valid_frame(const aow_lan_frame_t *frame)
{
    return frame && frame->payload_len <= AOW_LAN_MAX_FRAME_SIZE &&
           (!frame->payload_len || frame->payload);
}

/* Reserve without publishing a frame so broadcast can prepare every peer first. */
static bool reserve_send(aow_lan_conn_t *conn, size_t size)
{
    size_t pending = conn->end - conn->offset;
    if (size > QUEUE_BYTES - pending)
        return false;
    if (size <= conn->capacity - conn->end)
        return true;
    if (conn->offset) {
        memmove(conn->tx, conn->tx + conn->offset, pending);
        conn->offset = 0;
        conn->end = pending;
    }
    if (pending + size > conn->capacity) {
        size_t capacity = conn->capacity ? conn->capacity : 1024;
        while (capacity < pending + size)
            capacity *= 2;
        uint8_t *buffer = aow_realloc(conn->tx, capacity);
        if (!buffer)
            return false;
        conn->tx = buffer;
        conn->capacity = capacity;
    }
    return true;
}

static void append_frame(aow_lan_conn_t *conn, const aow_lan_frame_t *frame)
{
    uint8_t *p = conn->tx + conn->end;
    memcpy(p, "AOWM", 4);
    put16(p + 4, AOW_LAN_VERSION);
    put16(p + 6, frame->type);
    put32(p + 8, frame->seq);
    put32(p + 12, frame->turn);
    put32(p + 16, (uint32_t)frame->payload_len);
    put32(p + 20, frame_crc(p, frame));
    if (frame->payload_len)
        memcpy(p + HEADER_SIZE, frame->payload, frame->payload_len);
    conn->end += HEADER_SIZE + frame->payload_len;
}

static bool queue_frame(aow_lan_conn_t *conn, const aow_lan_frame_t *frame)
{
    if (!conn || conn->state != AOW_LAN_CONNECTED || !valid_frame(frame) ||
        !reserve_send(conn, HEADER_SIZE + frame->payload_len))
        return false;
    append_frame(conn, frame);
    return true;
}

static bool flush_stream(aow_lan_conn_t *conn)
{
    while (conn->offset < conn->end) {
        size_t size = conn->end - conn->offset;
#ifdef _WIN32
        int n = send(conn->fd, (const char *)conn->tx + conn->offset, (int)size, 0);
#else
        ssize_t n = send(conn->fd, conn->tx + conn->offset, size, MSG_NOSIGNAL);
#endif
        if (n < 0) {
            int error = socket_error;
            if (error == INTERRUPTED)
                continue;
            return would_block(error);
        }
        if (!n)
            return false;
        conn->offset += (size_t)n;
    }
    conn->offset = conn->end = 0;
    return true;
}

static bool parse_header(aow_lan_conn_t *conn)
{
    const uint8_t *p = conn->header;
    if (memcmp(p, "AOWM", 4) || get16(p + 4) != AOW_LAN_VERSION ||
        get32(p + 16) > AOW_LAN_MAX_FRAME_SIZE)
        return false;
    conn->partial.type = get16(p + 6);
    conn->partial.seq = get32(p + 8);
    conn->partial.turn = get32(p + 12);
    conn->partial.payload_len = get32(p + 16);
    return true;
}

static bool can_read(const aow_lan_conn_t *conn, const inbox_t *inbox)
{
    return inbox->count < RX_LIMIT && conn->partial.payload_len <= QUEUE_BYTES - inbox->bytes;
}

/* Read only the outstanding header or payload span. A full inbox leaves
 * subsequent bytes in the socket until the caller consumes frames. */
static bool read_stream(aow_lan_conn_t *conn, inbox_t *inbox)
{
    aow_lan_frame_t *frame = &conn->partial;
    while (can_read(conn, inbox)) {
        uint8_t *dst;
        size_t remaining;
        if (conn->received < HEADER_SIZE) {
            dst = conn->header + conn->received;
            remaining = HEADER_SIZE - conn->received;
        } else {
            if (!frame->payload) {
                frame->payload = aow_malloc(frame->payload_len);
                if (!frame->payload)
                    return false;
            }
            size_t offset = conn->received - HEADER_SIZE;
            dst = frame->payload + offset;
            remaining = frame->payload_len - offset;
        }
#ifdef _WIN32
        int n = recv(conn->fd, (char *)dst, (int)remaining, 0);
#else
        ssize_t n = recv(conn->fd, dst, remaining, 0);
#endif
        if (n < 0) {
            int error = socket_error;
            if (error == INTERRUPTED)
                continue;
            return would_block(error);
        }
        if (!n)
            return false;
        conn->received += (size_t)n;
        if (conn->received == HEADER_SIZE && !parse_header(conn))
            return false;
        if (conn->received != HEADER_SIZE + frame->payload_len)
            continue;
        if (frame_crc(conn->header, frame) != get32(conn->header + 20))
            return false;
        size_t index = (inbox->head + inbox->count) % RX_LIMIT;
        inbox->entries[index] = (received_t){ *frame, conn->id };
        ++inbox->count;
        inbox->bytes += frame->payload_len;
        *frame = (aow_lan_frame_t){0};
        conn->received = 0;
    }
    return true;
}

typedef struct {
    fd_set reads, writes, errors;
    int nfds;
} poll_set_t;

static void poll_init(poll_set_t *set)
{
    FD_ZERO(&set->reads);
    FD_ZERO(&set->writes);
    FD_ZERO(&set->errors);
    set->nfds = 0;
}

static void watch_socket(poll_set_t *set, aow_sock_t fd, bool reading, bool writing)
{
    if (reading)
        FD_SET(fd, &set->reads);
    if (writing)
        FD_SET(fd, &set->writes);
    FD_SET(fd, &set->errors);
#ifndef _WIN32
    if (fd >= set->nfds)
        set->nfds = fd + 1;
#endif
}

static void watch_stream(poll_set_t *set, const aow_lan_conn_t *conn, const inbox_t *inbox)
{
    watch_socket(set, conn->fd, can_read(conn, inbox),
                 conn->state == AOW_LAN_CONNECTING || conn->offset < conn->end);
}

static int poll_wait(poll_set_t *set, uint32_t timeout_ms)
{
    struct timeval timeout;
    timeout.tv_sec = (long)(timeout_ms / 1000u);
    timeout.tv_usec = (long)((timeout_ms % 1000u) * 1000u);
    int result = select(set->nfds, &set->reads, &set->writes, &set->errors, &timeout);
    return result < 0 && socket_error == INTERRUPTED ? 0 : result;
}

static void drive_stream(aow_lan_conn_t *conn, inbox_t *inbox, poll_set_t *set)
{
    bool reading = FD_ISSET(conn->fd, &set->reads) != 0;
    bool writing = FD_ISSET(conn->fd, &set->writes) != 0;
    bool exceptional = FD_ISSET(conn->fd, &set->errors) != 0;
    if (conn->state == AOW_LAN_CONNECTING && (reading || writing || exceptional)) {
        int error = 0;
        addr_len_t len = sizeof(error);
        if (getsockopt(conn->fd, SOL_SOCKET, SO_ERROR, (char *)&error, &len) != 0 || error) {
            disconnect_stream(conn);
            return;
        }
        conn->state = AOW_LAN_CONNECTED;
    }
    if ((reading && !read_stream(conn, inbox)) || exceptional ||
        (writing && !flush_stream(conn)))
        disconnect_stream(conn);
}

aow_lan_host_t *aow_lan_host_open(uint16_t port)
{
    aow_lan_host_t *host = aow_calloc(1, sizeof(*host));
    if (!host)
        return NULL;
    host->listener = bound_socket(SOCK_STREAM, port, &host->port);
    if (host->listener == AOW_INVALID_SOCK) {
        aow_free(host);
        return NULL;
    }
    if (listen(host->listener, SOMAXCONN) != 0) {
        socket_close(host->listener);
        host->listener = AOW_INVALID_SOCK;
        aow_free(host);
        return NULL;
    }
    for (size_t i = 0; i < AOW_LAN_MAX_REMOTE_PEERS; ++i) {
        host->slots[i].fd = AOW_INVALID_SOCK;
        host->slots[i].state = AOW_LAN_DISCONNECTED;
    }
    return host;
}

void aow_lan_host_close(aow_lan_host_t *host)
{
    if (!host)
        return;
    socket_close(host->listener);
    for (size_t i = 0; i < AOW_LAN_MAX_REMOTE_PEERS; ++i)
        disconnect_stream(&host->slots[i]);
    clear_inbox(&host->inbox);
    aow_free(host);
}

uint16_t aow_lan_host_bound_port(const aow_lan_host_t *host)
{
    return host ? host->port : 0;
}

size_t aow_lan_host_peers(const aow_lan_host_t *host, uint32_t peers[AOW_LAN_MAX_REMOTE_PEERS])
{
    size_t count = 0;
    if (!host)
        return 0;
    for (size_t i = 0; i < AOW_LAN_MAX_REMOTE_PEERS; ++i) {
        if (host->slots[i].id) {
            if (peers)
                peers[count] = host->slots[i].id;
            ++count;
        }
    }
    return count;
}

static aow_lan_conn_t *find_slot(aow_lan_host_t *host, uint32_t id)
{
    if (host) {
        for (size_t i = 0; i < AOW_LAN_MAX_REMOTE_PEERS; ++i)
            if (host->slots[i].id == id)
                return &host->slots[i];
    }
    return NULL;
}

static bool accept_peers(aow_lan_host_t *host)
{
    for (;;) {
        aow_sock_t fd = accept(host->listener, NULL, NULL);
        if (fd == AOW_INVALID_SOCK) {
            int error = socket_error;
            if (error == INTERRUPTED)
                continue;
            return would_block(error);
        }
        aow_lan_conn_t *slot = find_slot(host, 0);
        if (!slot || host->last_id == UINT32_MAX || !stream_setup(fd)) {
            socket_close(fd);
            continue;
        }
        slot->id = ++host->last_id;
        slot->fd = fd;
        slot->state = AOW_LAN_CONNECTED;
    }
}

bool aow_lan_host_poll(aow_lan_host_t *host, uint32_t timeout_ms)
{
    if (!host)
        return false;
    poll_set_t set;
    poll_init(&set);
    watch_socket(&set, host->listener, true, false);
    for (size_t i = 0; i < AOW_LAN_MAX_REMOTE_PEERS; ++i)
        if (host->slots[i].id)
            watch_stream(&set, &host->slots[i], &host->inbox);
    int result = poll_wait(&set, timeout_ms);
    if (result <= 0)
        return result == 0;
    if (FD_ISSET(host->listener, &set.errors))
        return false;
    for (size_t i = 0; i < AOW_LAN_MAX_REMOTE_PEERS; ++i)
        if (host->slots[i].id)
            drive_stream(&host->slots[i], &host->inbox, &set);
    return !FD_ISSET(host->listener, &set.reads) || accept_peers(host);
}

bool aow_lan_host_send(aow_lan_host_t *host, uint32_t peer, const aow_lan_frame_t *frame)
{
    return peer && queue_frame(find_slot(host, peer), frame);
}

bool aow_lan_host_broadcast(aow_lan_host_t *host, const aow_lan_frame_t *frame)
{
    if (!host || !valid_frame(frame))
        return false;
    for (size_t i = 0; i < AOW_LAN_MAX_REMOTE_PEERS; ++i) {
        aow_lan_conn_t *conn = &host->slots[i];
        if (conn->id && !reserve_send(conn, HEADER_SIZE + frame->payload_len))
            return false;
    }
    for (size_t i = 0; i < AOW_LAN_MAX_REMOTE_PEERS; ++i)
        if (host->slots[i].id)
            append_frame(&host->slots[i], frame);
    return true;
}

bool aow_lan_host_recv(aow_lan_host_t *host, uint32_t *peer, aow_lan_frame_t *frame)
{
    return host && peer && dequeue(&host->inbox, peer, frame);
}

bool aow_lan_host_disconnect(aow_lan_host_t *host, uint32_t peer)
{
    aow_lan_conn_t *conn = find_slot(host, peer);
    if (!peer || !conn)
        return false;
    disconnect_stream(conn);
    return true;
}

aow_lan_client_t *aow_lan_client_open(const char *ip, uint16_t port)
{
    struct sockaddr_in addr;
    if (!ip || !port || !destination(&addr, ip, port))
        return NULL;
    aow_sock_t fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd == AOW_INVALID_SOCK)
        return NULL;
    if (!stream_setup(fd)) {
        socket_close(fd);
        return NULL;
    }
    aow_lan_connection_state_t state = AOW_LAN_CONNECTED;
    if (connect(fd, (const struct sockaddr *)&addr, sizeof(addr)) != 0) {
        int error = socket_error;
        if (would_block(error) || error == IN_PROGRESS || error == INTERRUPTED)
            state = AOW_LAN_CONNECTING;
        else if (error != IS_CONNECTED) {
            socket_close(fd);
            return NULL;
        }
    }
    aow_lan_client_t *client = aow_calloc(1, sizeof(*client));
    if (!client) {
        socket_close(fd);
        return NULL;
    }
    client->conn.fd = fd;
    client->conn.state = state;
    return client;
}

void aow_lan_client_close(aow_lan_client_t *client)
{
    if (client) {
        disconnect_stream(&client->conn);
        clear_inbox(&client->inbox);
        aow_free(client);
    }
}

aow_lan_connection_state_t aow_lan_client_state(const aow_lan_client_t *client)
{
    return client ? client->conn.state : AOW_LAN_DISCONNECTED;
}

bool aow_lan_client_poll(aow_lan_client_t *client, uint32_t timeout_ms)
{
    if (!client || client->conn.state == AOW_LAN_DISCONNECTED)
        return false;
    poll_set_t set;
    poll_init(&set);
    watch_stream(&set, &client->conn, &client->inbox);
    int result = poll_wait(&set, timeout_ms);
    if (result < 0) {
        disconnect_stream(&client->conn);
        return false;
    }
    if (result)
        drive_stream(&client->conn, &client->inbox, &set);
    return true;
}

bool aow_lan_client_send(aow_lan_client_t *client, const aow_lan_frame_t *frame)
{
    return client && queue_frame(&client->conn, frame);
}

bool aow_lan_client_recv(aow_lan_client_t *client, aow_lan_frame_t *frame)
{
    return client && dequeue(&client->inbox, NULL, frame);
}
