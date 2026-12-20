#ifndef MCP_SERVER_H
#define MCP_SERVER_H

// Author: Lorenzo Sibi

#include <stddef.h>

#include "rpc.h"
#include "status.h"

typedef enum {
    /* Retained for source compatibility. Stateless servers start ready. */
    MCP_SERVER_CREATED = 0,
    MCP_SERVER_INITIALIZING,
    MCP_SERVER_READY,
    MCP_SERVER_CLOSING
} mcp_server_state;

/* json borrows the raw argument object, without a trailing NUL. The other
 * fields locate it in the request's token array for mcp_tool_get_argument. */
typedef struct {
    mcp_json_slice json;
    const char *source;
    const jsmntok_t *tokens;
    int index;
} mcp_tool_args;

/* Returns the JSON type or JSMN_UNDEFINED for a missing member. */
jsmntype_t mcp_tool_get_argument(const mcp_tool_args *args, const char *key, mcp_json_slice *value);
typedef int (*mcp_tool_fn)(const mcp_request *req, const mcp_tool_args *args, char *result_json, size_t result_cap, void *userdata);

/* TODO(server-api): replace raw JSON result callbacks with typed MCP content
 * builders once tools, resources, and prompts stabilize.
 *
 * Tool metadata strings are caller-owned and must outlive the server.
 * Return a single-line JSON object with a content array on success.
 * The server supplies resultType and serverInfo. The final response must
 * fit in the output buffer including these fields and the JSON-RPC envelope.
 * The request, arguments and member slices are valid only during the call.
 * The same server cannot dispatch or send while a callback uses its tokens.
 */

typedef struct mcp_server mcp_server;

/* No transport is opened. The server copies its identity. NULL selects the
 * defaults. Returns NULL on allocation failure or an oversized identity. */
mcp_server *mcp_server_create_core(const char *name, const char *version);
void mcp_server_destroy(mcp_server *server);
mcp_server_state mcp_server_get_state(const mcp_server *server);
/* Pass one NUL-terminated message and a separate response buffer. Returns
 * the JSON byte count (excluding NUL), zero for notifications, or MCP_ERROR
 * on local failure. Protocol errors are delivered as JSON responses. */
int mcp_server_handle_message(mcp_server *server, const char *line, char *out, size_t out_cap);

int mcp_server_add_tool(mcp_server *server, const char *name, const char *description, const char *input_schema_json, mcp_tool_fn callback, void *userdata);

#endif
