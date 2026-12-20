#pragma once

// Author: Lorenzo Sibi

#include <stddef.h>
#include <sys/types.h>

#define MCP_TRANSPORT_STDIO "stdio"
#define HTTP_TRANS  "http"

typedef struct mcp_transport_vtbl mcp_transport_vtbl;
typedef struct mcp_transport mcp_transport;

struct mcp_transport {
    const mcp_transport_vtbl *vtbl;
    const char *mechanism;
    unsigned char owner;

    int in_fd;
    int out_fd;
    unsigned owns_in : 1;
    unsigned owns_out : 1;

    char *rx_buf;
    size_t rx_len;
    size_t rx_cap;

    void *impl;
};

struct mcp_transport_vtbl {
    int (*open)(mcp_transport *t, const char *endpoint);
    int (*close)(mcp_transport *t);
    int (*send)(mcp_transport *t, const char *data, size_t len, int timeout_ms);
    int (*recv_line)(mcp_transport *t, char *out, size_t cap, int timeout_ms);
};

typedef struct {
    int to_child_w;
    int from_child_r;
    pid_t pid;
} mcp_stdio_child;

const mcp_transport_vtbl *mcp_stdio_get_transport_vtbl(void);
const mcp_transport_vtbl *mcp_transport_http_vtbl(void);
const mcp_transport_vtbl *mcp_transport_tcp_vtbl(void);

void mcp_stdio_bind_fds(mcp_transport *t, int in_fd, int out_fd, int owns_in, int owns_out);

mcp_transport *mcp_stdio_create_client_transport(void);
mcp_transport *mcp_stdio_create_server_transport(void);
mcp_transport *create_client_transport_http(void);
mcp_transport *create_server_transport_http(void);
