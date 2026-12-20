#pragma once

// Author: Lorenzo Sibi

#include <stddef.h>

#include "transport.h"
#include "rpc.h"

typedef enum {
    MCP_SERVER_CREATED = 0,
    MCP_SERVER_INITIALIZING,
    MCP_SERVER_READY,
    MCP_SERVER_CLOSING
} mcp_server_state;

typedef int (*mcp_tool_fn)(
    const mcp_request *req,
    const char *arguments_json,
    char *result_json,
    size_t result_cap,
    void *userdata
);

/* TODO(server-api): replace raw JSON result callbacks with typed MCP content
 * builders once tools, resources, and prompts stabilize.
 *
 * Tool metadata strings are caller-owned and must outlive the server.
 * Callback result_json must be a complete JSON object on success.
 * Server callbacks receive arguments_json as a null-terminated copy for milestone 1.
 */

typedef struct mcp_server mcp_server;


/* Server APIs */
mcp_server* mcp_server_create(const char* transport_str);
mcp_server* mcp_server_create_stdio(const char *name, const char *version);
int mcp_server_recv(mcp_server* s, char* out, size_t cap, int timeout_ms);
int mcp_server_send(mcp_server* s, const char* method, const char* params_json);
void mcp_server_destroy(mcp_server* s);
int mcp_server_run(mcp_server* server);
mcp_server_state mcp_server_get_state(const mcp_server *server);
int mcp_server_handle_message(mcp_server *server, const char *line, char *out, size_t out_cap);

int mcp_server_add_tool(mcp_server *server, const char *name, const char *description, const char *input_schema_json, mcp_tool_fn callback, void *userdata);

mcp_stdio_child mcp_stdio_spawn_server(const char *server_exe); // sdtio helper function for launching server as subprocess
