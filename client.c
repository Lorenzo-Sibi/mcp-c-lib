#include "client.h"
#include "status.h"
#include "rpc_internal.h"
#include "json_internal.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

#define MCP_VERSION_FIELD "\"" MCP_META_VERSION "\":\"" MCP_PROTOCOL_VERSION "\""
#define MCP_CAPABILITIES_FIELD "\"" MCP_META_CAPABILITIES "\":{}"
#define MCP_CLIENT_FIELD "\"" MCP_META_CLIENT "\":{\"name\":\"mcp-c-lib\",\"version\":\"" MCP_LIBRARY_VERSION "\"}"

/* Fill in missing fields without replacing application metadata such as progressToken. */
static int add_request_meta(char *params, int len, size_t cap, jsmntok_t *tokens)
{
    int count = mcp_json_parse_bounded(params, len, tokens, MCP_RPC_TOKEN_CAP, 1);
    if (count < 1 || tokens[0].type != JSMN_OBJECT || strpbrk(params, "\r\n")) return MCP_ERROR;
    /* Include the JSON-RPC envelope and every member inserted below. */
    count += 8;

    int meta = mcp_json_get_member(params, tokens, 0, "_meta");
    if (meta < 0) {
        if (count + 12 > MCP_RPC_TOKEN_CAP || MCP_JSON_MAX_DEPTH < 4) return MCP_ERROR;
        return mcp_rpc_prepend_member(params, cap, &tokens[0],
            MCP_RPC_LITERAL("\"_meta\":{" MCP_VERSION_FIELD "," MCP_CAPABILITIES_FIELD "," MCP_CLIENT_FIELD "}"));
    }
    if (tokens[meta].type != JSMN_OBJECT) return MCP_ERROR;
    int version = mcp_json_get_member(params, tokens, meta, MCP_META_VERSION);
    int caps = mcp_json_get_member(params, tokens, meta, MCP_META_CAPABILITIES);
    int info = mcp_json_get_member(params, tokens, meta, MCP_META_CLIENT);
    if ((version >= 0 && (tokens[version].type != JSMN_STRING ||
                          !mcp_json_match_token(params, tokens[version], MCP_PROTOCOL_VERSION))) ||
        (caps >= 0 && tokens[caps].type != JSMN_OBJECT) ||
        (info >= 0 && tokens[info].type != JSMN_OBJECT)) return MCP_ERROR;

    if (info < 0 && MCP_JSON_MAX_DEPTH < 4) return MCP_ERROR;
    count += (version < 0 ? 2 : 0) + (caps < 0 ? 2 : 0) + (info < 0 ? 6 : 0);
    if (count > MCP_RPC_TOKEN_CAP) return MCP_ERROR;
    if (info < 0 && mcp_rpc_prepend_member(params, cap, &tokens[meta], MCP_RPC_LITERAL(MCP_CLIENT_FIELD))) return MCP_ERROR;
    if (caps < 0 && mcp_rpc_prepend_member(params, cap, &tokens[meta], MCP_RPC_LITERAL(MCP_CAPABILITIES_FIELD))) return MCP_ERROR;
    if (version < 0 && mcp_rpc_prepend_member(params, cap, &tokens[meta], MCP_RPC_LITERAL(MCP_VERSION_FIELD))) return MCP_ERROR;
    return 0;
}

int mcp_client_encode(mcp_client *client, const char *method, const char *params_json,
                      char *out, size_t cap)
{
    if (!client || !method || !out || cap < 2) return MCP_ERROR;
    if (cap > MCP_MAX_MESSAGE_BYTES + 1u) cap = MCP_MAX_MESSAGE_BYTES + 1u;
    if (strncmp(method, "notifications/", 14) == 0) {
        return mcp_rpc_write_notification(out, cap, method, params_json, client->tokens);
    }

    char escaped[256];
    if (mcp_json_escape_string(escaped, sizeof(escaped), method) < 0) return MCP_ERROR;
    int n = snprintf(out, cap, "{\"jsonrpc\":\"2.0\",\"id\":%d,\"method\":\"%s\",\"params\":",
                     client->next_msg_id, escaped);
    if (n < 0 || (size_t)n >= cap - 1) return MCP_ERROR;

    /* Reserve one byte for the enclosing JSON-RPC brace. */
    char *params = out + n;
    size_t remaining = cap - (size_t)n - 1;
    if (!params_json) params_json = "{}";
    int input_len = mcp_json_measure(params_json, remaining - 1);
    if (input_len < 0) return MCP_ERROR;
    memcpy(params, params_json, (size_t)input_len + 1);
    if (add_request_meta(params, input_len, remaining, client->tokens) != 0) return MCP_ERROR;
    size_t len = strlen(params);
    memcpy(params + len, "}", 2);
    client->next_msg_id = client->next_msg_id == INT_MAX ? 1 : client->next_msg_id + 1;
    return n + (int)len + 1;
}
