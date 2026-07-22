#include "message.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "status.h"

#define MCP_RPC_TOKEN_CAP 128

static int parse_long_token(const char *json, jsmntok_t token, long *out)
{
    if (!json || !out || token.type != JSMN_PRIMITIVE || token.start < 0 || token.end <= token.start) {
        return MCP_RPC_INVALID_REQUEST;
    }

    size_t len = (size_t)(token.end - token.start);
    if (len >= 64) return MCP_RPC_INVALID_REQUEST;

    char buf[64];
    memcpy(buf, json + token.start, len);
    buf[len] = '\0';

    char *end = NULL;
    long value = strtol(buf, &end, 10);
    if (!end || *end != '\0') return MCP_RPC_INVALID_REQUEST;

    *out = value;
    return 0;
}

static int parse_long_slice(const char *ptr, size_t len, long *out)
{
    if (!ptr || !out || len == 0 || len >= 64) return MCP_RPC_INVALID_REQUEST;

    char buf[64];
    memcpy(buf, ptr, len);
    buf[len] = '\0';

    char *end = NULL;
    long value = strtol(buf, &end, 10);
    if (!end || *end != '\0') return MCP_RPC_INVALID_REQUEST;

    *out = value;
    return 0;
}

static void clear_message(mcp_rpc_message *out)
{
    memset(out, 0, sizeof(*out));
    out->kind = MCP_RPC_KIND_INVALID;
    out->request.rpc_id.type = MCP_RPC_ID_NONE;
}

static mcp_rpc_id number_id(long id)
{
    mcp_rpc_id rpc_id;
    rpc_id.type = MCP_RPC_ID_NUMBER;
    rpc_id.number = id;
    rpc_id.string.ptr = NULL;
    rpc_id.string.len = 0;
    return rpc_id;
}

static int write_id_member(char *out, size_t cap, const mcp_rpc_id *id)
{
    if (!out || cap == 0) return MCP_ERROR;

    if (!id || id->type == MCP_RPC_ID_NONE) {
        int n = snprintf(out, cap, "\"id\":null");
        return (n >= 0 && (size_t)n < cap) ? n : MCP_ERROR;
    }

    if (id->type == MCP_RPC_ID_NUMBER) {
        int n = snprintf(out, cap, "\"id\":%ld", id->number);
        return (n >= 0 && (size_t)n < cap) ? n : MCP_ERROR;
    }

    if (id->type == MCP_RPC_ID_STRING && id->string.ptr) {
        int n = snprintf(out, cap, "\"id\":\"%.*s\"", (int)id->string.len, id->string.ptr);
        return (n >= 0 && (size_t)n < cap) ? n : MCP_ERROR;
    }

    return MCP_ERROR;
}

static int is_ws(char ch)
{
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

static const char *skip_ws(const char *p)
{
    while (p && is_ws(*p)) p++;
    return p;
}

static const char *skip_json_string(const char *p)
{
    if (!p || *p != '"') return NULL;
    p++;
    while (*p) {
        if (*p == '\\' && p[1] != '\0') {
            p += 2;
            continue;
        }
        if (*p == '"') return p + 1;
        p++;
    }
    return NULL;
}

static int parse_recoverable_id_value(const char *p, mcp_rpc_id *out)
{
    p = skip_ws(p);
    if (!p || !out) return MCP_RPC_INVALID_REQUEST;

    memset(out, 0, sizeof(*out));
    out->type = MCP_RPC_ID_NONE;

    if (*p == '"') {
        const char *start = p + 1;
        const char *end = skip_json_string(p);
        if (!end) return MCP_RPC_INVALID_REQUEST;
        out->type = MCP_RPC_ID_STRING;
        out->number = 0;
        out->string.ptr = start;
        out->string.len = (size_t)((end - 1) - start);
        return 0;
    }

    if (*p == '-' || (*p >= '0' && *p <= '9')) {
        const char *start = p;
        if (*p == '-') p++;
        while (*p >= '0' && *p <= '9') p++;

        long value = 0;
        if (parse_long_slice(start, (size_t)(p - start), &value) != 0) {
            return MCP_RPC_INVALID_REQUEST;
        }

        out->type = MCP_RPC_ID_NUMBER;
        out->number = value;
        out->string.ptr = NULL;
        out->string.len = 0;
        return 0;
    }

    return MCP_RPC_INVALID_REQUEST;
}

int mcp_rpc_recover_id(const char *json, mcp_rpc_id *out)
{
    if (!json || !out) return MCP_RPC_INVALID_REQUEST;

    memset(out, 0, sizeof(*out));
    out->type = MCP_RPC_ID_NONE;

    int depth = 0;
    const char *p = json;
    while (*p) {
        if (*p == '"') {
            const char *key_start = p + 1;
            const char *after_string = skip_json_string(p);
            if (!after_string) return MCP_RPC_INVALID_REQUEST;

            if (depth == 1 &&
                (size_t)((after_string - 1) - key_start) == 2 &&
                strncmp(key_start, "id", 2) == 0) {
                const char *colon = skip_ws(after_string);
                if (!colon || *colon != ':') return MCP_RPC_INVALID_REQUEST;
                return parse_recoverable_id_value(colon + 1, out);
            }

            p = after_string;
            continue;
        }

        if (*p == '{') depth++;
        else if (*p == '}' && depth > 0) depth--;
        p++;
    }

    return MCP_RPC_INVALID_REQUEST;
}

int mcp_rpc_decode(const char *json, mcp_rpc_message *out)
{
    if (!json || !out) return MCP_RPC_INVALID_REQUEST;

    clear_message(out);

    jsmntok_t tokens[MCP_RPC_TOKEN_CAP];
    int count = mcp_json_parse(json, tokens, MCP_RPC_TOKEN_CAP);
    if (count < 0) return MCP_RPC_PARSE_ERROR;
    if (count == 0 || tokens[0].type != JSMN_OBJECT) return MCP_RPC_INVALID_REQUEST;

    int jsonrpc_index = mcp_json_obj_get(json, tokens, 0, "jsonrpc");
    if (jsonrpc_index < 0 ||
        tokens[jsonrpc_index].type != JSMN_STRING ||
        !mcp_json_slice_eq(json, tokens[jsonrpc_index], "2.0")) {
        return MCP_RPC_INVALID_REQUEST;
    }

    int method_index = mcp_json_obj_get(json, tokens, 0, "method");
    if (method_index < 0 || tokens[method_index].type != JSMN_STRING) {
        return MCP_RPC_INVALID_REQUEST;
    }

    int params_index = mcp_json_obj_get(json, tokens, 0, "params");
    mcp_json_slice params = {0};
    if (params_index > 0) {
        params = mcp_json_slice_from_token(json, tokens[params_index]);
    }

    int id_index = mcp_json_obj_get(json, tokens, 0, "id");
    if (id_index < 0) {
        out->kind = MCP_RPC_KIND_NOTIFICATION;
        out->notification.method = mcp_json_slice_from_token(json, tokens[method_index]);
        out->notification.params_json = params;
        return 0;
    }

    if (tokens[id_index].type == JSMN_PRIMITIVE &&
        mcp_json_slice_eq(json, tokens[id_index], "null")) {
        return MCP_RPC_INVALID_REQUEST;
    }
    if (tokens[id_index].type == JSMN_STRING) {
        out->kind = MCP_RPC_KIND_REQUEST;
        out->request.id = 0;
        out->request.has_id = 1;
        out->request.rpc_id.type = MCP_RPC_ID_STRING;
        out->request.rpc_id.number = 0;
        out->request.rpc_id.string = mcp_json_slice_from_token(json, tokens[id_index]);
        out->request.method = mcp_json_slice_from_token(json, tokens[method_index]);
        out->request.params_json = params;
        return 0;
    }

    if (tokens[id_index].type != JSMN_PRIMITIVE) {
        return MCP_RPC_INVALID_REQUEST;
    }

    long id = 0;
    int rc = parse_long_token(json, tokens[id_index], &id);
    if (rc != 0) return rc;

    out->kind = MCP_RPC_KIND_REQUEST;
    out->request.id = id;
    out->request.has_id = 1;
    out->request.rpc_id = number_id(id);
    out->request.method = mcp_json_slice_from_token(json, tokens[method_index]);
    out->request.params_json = params;
    return 0;
}

int mcp_rpc_write_result_id(char *out, size_t cap, const mcp_rpc_id *id, const char *result_json)
{
    if (!out || cap == 0) return MCP_ERROR;
    if (!result_json) result_json = "{}";

    char id_member[256];
    int id_len = write_id_member(id_member, sizeof(id_member), id);
    if (id_len < 0) return MCP_ERROR;

    int n = snprintf(out, cap, "{\"jsonrpc\":\"2.0\",%s,\"result\":%s}", id_member, result_json);
    if (n < 0 || (size_t)n >= cap) {
        if (cap > 0) out[0] = '\0';
        return MCP_ERROR;
    }

    return n;
}

int mcp_rpc_write_result(char *out, size_t cap, long id, const char *result_json)
{
    mcp_rpc_id rpc_id = number_id(id);
    return mcp_rpc_write_result_id(out, cap, &rpc_id, result_json);
}

int mcp_rpc_write_error_id(char *out,
                           size_t cap,
                           const mcp_rpc_id *id,
                           int code,
                           const char *message,
                           const char *data_json)
{
    if (!out || cap == 0 || !message) return MCP_ERROR;

    char escaped[256];
    if (mcp_json_escape_string(escaped, sizeof(escaped), message) < 0) return MCP_ERROR;

    char id_member[256];
    int id_len = write_id_member(id_member, sizeof(id_member), id);
    if (id_len < 0) return MCP_ERROR;

    int n;
    if (data_json) {
        n = snprintf(out, cap,
                     "{\"jsonrpc\":\"2.0\",%s,\"error\":{\"code\":%d,\"message\":\"%s\",\"data\":%s}}",
                     id_member,
                     code,
                     escaped,
                     data_json);
    } else {
        n = snprintf(out, cap,
                     "{\"jsonrpc\":\"2.0\",%s,\"error\":{\"code\":%d,\"message\":\"%s\"}}",
                     id_member,
                     code,
                     escaped);
    }

    if (n < 0 || (size_t)n >= cap) {
        out[0] = '\0';
        return MCP_ERROR;
    }

    return n;
}

int mcp_rpc_write_error(char *out,
                        size_t cap,
                        int has_id,
                        long id,
                        int code,
                        const char *message,
                        const char *data_json)
{
    mcp_rpc_id rpc_id = number_id(id);
    return mcp_rpc_write_error_id(out, cap, has_id ? &rpc_id : NULL, code, message, data_json);
}
