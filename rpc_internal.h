#ifndef MCP_RPC_INTERNAL_H
#define MCP_RPC_INTERNAL_H

#include "rpc.h"

#include "mcp_config.h"

#define MCP_META_VERSION "io.modelcontextprotocol/protocolVersion"
#define MCP_META_CAPABILITIES "io.modelcontextprotocol/clientCapabilities"
#define MCP_META_CLIENT "io.modelcontextprotocol/clientInfo"
#define MCP_META_SERVER "io.modelcontextprotocol/serverInfo"

#define MCP_RPC_LITERAL(text) ((mcp_json_slice){ (text), sizeof(text) - 1 })

/* Insert before existing members. Only the target and its ancestors retain
 * valid start offsets afterwards. Use innermost objects first. */
int mcp_rpc_prepend_member(char *json, size_t cap, jsmntok_t *object, mcp_json_slice member);

/* Keep the tokens alive through dispatch so params need no second parse. */
int mcp_rpc_decode_tokens(const char *json, int len, mcp_rpc_message *out, jsmntok_t tokens[MCP_RPC_TOKEN_CAP], int *params_index);
int mcp_rpc_write_result_prefix(char *out, size_t cap, const mcp_rpc_id *id);
int mcp_rpc_write_notification(char *out, size_t cap, const char *method, const char *params, jsmntok_t *tokens);
int mcp_rpc_write_version_error(char *out, size_t cap, const mcp_rpc_id *id, mcp_json_slice requested);

#endif
