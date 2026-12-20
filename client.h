#ifndef MCP_CLIENT_H
#define MCP_CLIENT_H

#include <stddef.h>
#include "mcp_config.h"
#include "rpc.h"
#include "status.h"
#include "transport.h"

typedef struct {
    mcp_transport *transport;
    int next_msg_id;
    jsmntok_t tokens[MCP_RPC_TOKEN_CAP];
} mcp_client;

/* Caller-owned. No open, close or destroy is needed for in-memory use. */
#define MCP_CLIENT_INIT { .next_msg_id = 1 }

/* Encode one NUL-terminated message without transport framing. The return
 * value excludes the NUL. On failure, returns MCP_ERROR and leaves the
 * request ID unchanged. Use separate input and output buffers.
 * Notifications do not consume IDs. */
int mcp_client_encode(mcp_client *client, const char *method, const char *params_json, char *out, size_t cap);

#endif
