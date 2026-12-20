#ifndef MCP_TRANSPORT_H
#define MCP_TRANSPORT_H

#include <stddef.h>

typedef struct mcp_transport_vtbl mcp_transport_vtbl;
typedef struct mcp_transport mcp_transport;

struct mcp_transport {
    const mcp_transport_vtbl *vtbl;
    void *impl;
};

struct mcp_transport_vtbl {
    int (*open)(mcp_transport *t, const char *endpoint);
    int (*close)(mcp_transport *t);
    int (*send)(mcp_transport *t, const char *data, size_t len, int timeout_ms);
    int (*recv_line)(mcp_transport *t, char *out, size_t cap, int timeout_ms);
};

#endif
