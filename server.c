#include "server_storage.h"

#include <stdio.h>
#include <string.h>

#include "rpc_internal.h"
#include "json_internal.h"
#include "status.h"

#define MCP_META_PREFIX "\"_meta\":{"
#define MCP_CACHE_HINTS "\"ttlMs\":0,\"cacheScope\":\"private\""

static int server_info(const char *server_name, const char *server_version, char *out, size_t cap)
{
    char name[256];
    char version[128];
    if (mcp_json_escape_string(name, sizeof(name), server_name) < 0 ||
        mcp_json_escape_string(version, sizeof(version), server_version) < 0) {
        return MCP_ERROR;
    }
    int n = snprintf(out, cap, MCP_META_PREFIX "\"" MCP_META_SERVER "\":{\"name\":\"%s\",\"version\":\"%s\"}}",
                     name, version);
    return (n >= 0 && (size_t)n < cap) ? 0 : MCP_ERROR;
}

mcp_server *mcp_server_init(mcp_server *s, const char *name, const char *version)
{
    if (!s) return NULL;
    s->transport = NULL;
    s->release = NULL;
    s->in_callback = 0;
    if (server_info(name ? name : "mcp-c-lib", version ? version : MCP_LIBRARY_VERSION,
                    s->info, sizeof(s->info)) != 0) return NULL;
    s->tool_count = 0;
    return s;
}

void mcp_server_destroy(mcp_server *server)
{
    if (server && server->release) server->release(server);
}

jsmntype_t mcp_tool_get_argument(const mcp_tool_args *args, const char *key, mcp_json_slice *value)
{
    if (!value) return JSMN_UNDEFINED;
    *value = (mcp_json_slice){0};
    if (!args) return JSMN_UNDEFINED;
    int index = mcp_json_get_member(args->source, args->tokens, args->index, key);
    if (index < 0) return JSMN_UNDEFINED;
    *value = mcp_json_get_slice(args->source, args->tokens[index]);
    return args->tokens[index].type;
}

mcp_server_state mcp_server_get_state(const mcp_server *server) {
    return server ? MCP_SERVER_READY : MCP_SERVER_CLOSING;
}

static int slice_eq(mcp_json_slice slice, const char *literal) {
    size_t len = strlen(literal);
    return slice.ptr && slice.len == len && strncmp(slice.ptr, literal, len) == 0;
}

static int write_server_error(char *out, size_t out_cap, const mcp_request *req, int code, const char *message) {
    return mcp_rpc_write_error_with_id(out, out_cap, req ? &req->rpc_id : NULL, code, message, NULL);
}

static int append(char *out, size_t cap, size_t *used, const char *text)
{
    size_t len = strlen(text);
    if (len >= cap - *used) return MCP_ERROR;
    memcpy(out + *used, text, len + 1);
    *used += len;
    return 0;
}

static int append_escaped(char *out, size_t cap, size_t *used, const char *text)
{
    int len = mcp_json_escape_string(out + *used, cap - *used, text);
    if (len < 0) return MCP_ERROR;
    *used += (size_t)len;
    return 0;
}

static int is_batch_message(const char *line) {
    if (!line) return 0;
    while (*line == ' ' || *line == '\t' || *line == '\r' || *line == '\n') line++;
    return *line == '[';
}

static int find_tool(const mcp_server *server, mcp_json_slice name) {
    if (!server || !name.ptr) return -1;

    for (size_t i = 0; i < server->tool_count; i++) {
        if (slice_eq(name, server->tools[i].name)) return (int)i;
    }

    return -1;
}

/* Discovery and listing share the same response metadata and cache policy. */
static int write_catalog(const mcp_server *server, int discover,
                         char *out, size_t cap, size_t used)
{
    if (append(out, cap, &used, "{\"resultType\":\"complete\",") ||
        append(out, cap, &used, server->info) ||
        append(out, cap, &used, "," MCP_CACHE_HINTS ",")) return MCP_ERROR;
    if (discover) {
        if (append(out, cap, &used, "\"supportedVersions\":[\"" MCP_PROTOCOL_VERSION "\"],"
                   "\"capabilities\":{\"tools\":{\"listChanged\":false}}}}")) return MCP_ERROR;
        return (int)used;
    }

    if (append(out, cap, &used, "\"tools\":[")) return MCP_ERROR;
    for (size_t i = 0; i < server->tool_count; i++) {
        const mcp_tool_entry *tool = &server->tools[i];
        if ((i && append(out, cap, &used, ",")) ||
            append(out, cap, &used, "{\"name\":\"") ||
            append_escaped(out, cap, &used, tool->name) ||
            append(out, cap, &used, "\",\"description\":\"") ||
            append_escaped(out, cap, &used, tool->description) ||
            append(out, cap, &used, "\",\"inputSchema\":") ||
            append(out, cap, &used, tool->input_schema_json) ||
            append(out, cap, &used, "}")) return MCP_ERROR;
    }
    if (append(out, cap, &used, "]}}")) return MCP_ERROR;
    return (int)used;
}

/* Preserve callback-defined fields and metadata. The server owns its identity. */
static int finish_tool_result(char *result, size_t cap, jsmntok_t *tokens, const char *info)
{
    int len = mcp_json_measure(result, cap - 1);
    if (len < 0 || strpbrk(result, "\r\n") ||
        mcp_json_parse_bounded(result, len, tokens, MCP_RPC_TOKEN_CAP, 0) <= 0 ||
        tokens[0].type != JSMN_OBJECT) {
        return MCP_ERROR;
    }
    int type = mcp_json_get_member(result, tokens, 0, "resultType");
    int content = mcp_json_get_member(result, tokens, 0, "content");
    int meta = mcp_json_get_member(result, tokens, 0, "_meta");
    if (content < 0 || tokens[content].type != JSMN_ARRAY) return MCP_ERROR;
    if (type >= 0 && (tokens[type].type != JSMN_STRING ||
                      !mcp_json_match_token(result, tokens[type], "complete"))) return MCP_ERROR;
    mcp_json_slice field = { info, strlen(info) };
    if (meta >= 0) {
        if (tokens[meta].type != JSMN_OBJECT ||
            mcp_json_get_member(result, tokens, meta, MCP_META_SERVER) >= 0) return MCP_ERROR;
        /* Reuse the inner serverInfo member without nesting a second _meta. */
        field.ptr += sizeof(MCP_META_PREFIX) - 1;
        field.len -= sizeof(MCP_META_PREFIX);
    }
    if (mcp_rpc_prepend_member(result, cap, &tokens[meta >= 0 ? meta : 0], field)) return MCP_ERROR;
    if (type < 0 && mcp_rpc_prepend_member(result, cap, &tokens[0],
            MCP_RPC_LITERAL("\"resultType\":\"complete\""))) return MCP_ERROR;
    return (int)strlen(result);
}

static int write_tool_call(mcp_server *server, const mcp_request *req, const char *line,
                           jsmntok_t *tokens, int params,
                           char *out, size_t cap, size_t used)
{
    int name = mcp_json_get_member(line, tokens, params, "name");
    if (name < 0 || tokens[name].type != JSMN_STRING) {
        return write_server_error(out, cap, req, MCP_RPC_INVALID_PARAMS, "Missing tool name");
    }
    int index = find_tool(server, mcp_json_get_slice(line, tokens[name]));
    if (index < 0) return write_server_error(out, cap, req, MCP_RPC_INVALID_PARAMS, "Unknown tool");

    int args = mcp_json_get_member(line, tokens, params, "arguments");
    if (args >= 0 && tokens[args].type != JSMN_OBJECT) {
        return write_server_error(out, cap, req, MCP_RPC_INVALID_PARAMS, "Invalid tool arguments");
    }
    mcp_tool_args arguments = { {"{}", 2}, line, tokens, args };
    if (args >= 0) arguments.json = mcp_json_get_slice(line, tokens[args]);

    /* Reserve one byte for the final JSON-RPC brace, in addition to the NUL. */
    if (cap - used < 4) return MCP_ERROR;
    char *result = out + used;
    size_t result_cap = cap - used - 1;
    result[0] = '\0';
    const mcp_tool_entry *tool = &server->tools[index];
    server->in_callback = 1;
    int status = tool->callback(req, &arguments, result, result_cap, tool->userdata);
    server->in_callback = 0;
    if (status != 0) {
        int n = snprintf(result, result_cap,
                         "{\"content\":[{\"type\":\"text\",\"text\":\"tool failed\"}],\"isError\":true}");
        if (n < 0 || (size_t)n >= result_cap) return MCP_ERROR;
    }
    /* Request slices point into line, so the token buffer can now be reused. */
    int n = finish_tool_result(result, result_cap, tokens, server->info);
    if (n < 0) return MCP_ERROR;
    used += (size_t)n;
    out[used++] = '}';
    out[used] = '\0';
    return (int)used;
}

int mcp_server_handle_message(mcp_server *server, const char *line, char *out, size_t out_cap) {
    if (!server || server->in_callback || !line || !out || out_cap == 0) return MCP_ERROR;

    int len = mcp_json_measure(line, MCP_MAX_MESSAGE_BYTES);
    if (len < 0) return MCP_ERROR;
    if (out_cap > MCP_MAX_RESPONSE_BYTES + 1u) out_cap = MCP_MAX_RESPONSE_BYTES + 1u;
    if (is_batch_message(line)) {
        return mcp_rpc_write_error_with_id(out, out_cap, NULL, MCP_RPC_INVALID_REQUEST,
                                           "Batch messages are not supported", NULL);
    }

    mcp_rpc_message msg;
    jsmntok_t *tokens = server->tokens;
    int params;
    int rc = mcp_rpc_decode_tokens(line, len, &msg, tokens, &params);
    if (rc != 0) {
        const char *message = (rc == MCP_RPC_PARSE_ERROR) ? "Parse error" : "Invalid Request";
        mcp_rpc_id recovered_id;
        const mcp_rpc_id *error_id = NULL;
        if (mcp_rpc_recover_id(line, &recovered_id) == 0) {
            error_id = &recovered_id;
        }
        return mcp_rpc_write_error_with_id(out, out_cap, error_id, rc, message, NULL);
    }

    if (msg.kind == MCP_RPC_KIND_NOTIFICATION) return 0;

    const mcp_request *req = &msg.request;
    int meta = mcp_json_get_member(line, tokens, params, "_meta");
    int version = mcp_json_get_member(line, tokens, meta, MCP_META_VERSION);
    int caps = mcp_json_get_member(line, tokens, meta, MCP_META_CAPABILITIES);
    if (version < 0 || tokens[version].type != JSMN_STRING ||
        caps < 0 || tokens[caps].type != JSMN_OBJECT) {
        return write_server_error(out, out_cap, req, MCP_RPC_INVALID_PARAMS,
            "Expected params._meta with protocolVersion and clientCapabilities (MCP "
            MCP_PROTOCOL_VERSION ")");
    }
    if (!mcp_json_match_token(line, tokens[version], MCP_PROTOCOL_VERSION)) {
        return mcp_rpc_write_version_error(out, out_cap, &req->rpc_id,
                                           mcp_json_get_slice(line, tokens[version]));
    }

    int discover = slice_eq(req->method, MCP_METHOD_SERVER_DISCOVER);
    int call = slice_eq(req->method, MCP_METHOD_TOOLS_CALL);
    if (!discover && !call && !slice_eq(req->method, MCP_METHOD_TOOLS_LIST)) {
        return write_server_error(out, out_cap, req, MCP_RPC_METHOD_NOT_FOUND, "Method not found");
    }

    int prefix = mcp_rpc_write_result_prefix(out, out_cap, &req->rpc_id);
    if (prefix < 0) return MCP_ERROR;
    int n = call ? write_tool_call(server, req, line, tokens, params, out, out_cap, (size_t)prefix)
                 : write_catalog(server, discover, out, out_cap, (size_t)prefix);
    if (n < 0) {
        return write_server_error(out, out_cap, req, MCP_RPC_INTERNAL_ERROR, "Invalid or oversized result");
    }
    return n;
}

int mcp_server_add_tool(mcp_server *server, const char *name, const char *description, const char *input_schema_json, mcp_tool_fn callback, void *userdata) {
    if (!server || !name || !callback) return MCP_ERROR;
    if (server->tool_count >= MCP_MAX_TOOLS) return MCP_ERROR;

    // TODO: in the future could be enhanced by a specific datastructure, maybe bloom filters??
    for (size_t i = 0; i < server->tool_count; i++) {
        if (strcmp(server->tools[i].name, name) == 0) return MCP_ERROR;
    }

    mcp_tool_entry *tool = &server->tools[server->tool_count++];
    tool->name = name;
    tool->description = description ? description : "";
    tool->input_schema_json = input_schema_json ? input_schema_json : "{\"type\":\"object\"}";
    tool->callback = callback;
    tool->userdata = userdata;
    return 0;
}
