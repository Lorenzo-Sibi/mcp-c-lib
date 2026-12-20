#ifndef MCP_SERVER_STORAGE_H
#define MCP_SERVER_STORAGE_H

#include "mcp_config.h"
#include "server.h"
#include "transport.h"

/* Opt in to the concrete layout for static allocation in C99. All fields are
 * private to the library. Recompile the application when changing limits. */
typedef struct {
    const char *name;
    const char *description;
    const char *input_schema_json;
    mcp_tool_fn callback;
    void *userdata;
} mcp_tool_entry;

struct mcp_server {
    mcp_transport *transport;
    void (*release)(mcp_server *server);
    int in_callback;
    char info[512];
    mcp_tool_entry tools[MCP_MAX_TOOLS];
    size_t tool_count;
    jsmntok_t tokens[MCP_RPC_TOKEN_CAP];
};

/* Initialize fresh or previously destroyed storage. Destroy never frees it. */
mcp_server *mcp_server_init(mcp_server *storage, const char *name, const char *version);

#endif
