#include "server.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "status.h"

/* Server base APIs Implementation */

#define MCP_SERVER_PARAM_CAP        MCP_MAX_MESSAGE_BYTES
#define MCP_SERVER_TOOL_RESULT_CAP  MCP_MAX_RESPONSE_BYTES

typedef struct {
    const char *name;
    const char *description;
    const char *input_schema_json;
    mcp_tool_fn callback;
    void *userdata;
} mcp_tool_entry;

struct mcp_server {
    mcp_transport *transport;
    int next_msg_id;
    mcp_server_state state;
    const char *name;
    const char *version;
    mcp_tool_entry tools[MCP_MAX_TOOLS];
    size_t tool_count;
};


mcp_server* mcp_server_create(const char *transport_str) {
    if (strncmp(transport_str, MCP_TRANSPORT_STDIO, 5) == 0) {
        return mcp_server_create_stdio("mcp-c-lib", "0.1.0");
    }
    return NULL;
}

mcp_server* mcp_server_create_stdio(const char *name, const char *version) {
    mcp_server* s = (mcp_server*)malloc(sizeof(*s));
    if (!s) {
        perror("malloc: mcp_server");
        return NULL;
    }

    mcp_transport *transport = mcp_stdio_create_server_transport();
    if (!transport) {
        free(s);
        return NULL;
    }

    s->transport = transport;
    s->next_msg_id = 1;
    s->state = MCP_SERVER_CREATED;
    s->name = name ? name : "mcp-c-lib";
    s->version = version ? version : "0.1.0";
    s->tool_count = 0;
    return s;
}

void mcp_server_destroy(mcp_server *s) {
    if(!s) return;
    s->transport->vtbl->close(s->transport);
    free(s->transport);
    free(s);
}

int mcp_server_recv(mcp_server *s, char *out, size_t cap, int timeout_ms) {
    if(!s || !out || cap == 0) return MCP_ERROR;
    int result = s->transport->vtbl->recv_line(s->transport, out, cap, timeout_ms);
    if(result == MCP_ERROR) {
        perror("server recv");
        return result;
    }
    fprintf(stderr, "[S] Received (%d bytes): %s", result, out);
    if(result == 0) fprintf(stderr, "\n");
    return result;
}

int mcp_server_send(mcp_server *s, const char *method, const char *params_json) {
    if(!s || !method) return -1;
    char buffer[1024];
    char* content;
    if (!params_json) content = "{\"jsonrpc\":\"2.0\",\"id\":%d,\"result\":{}}\n";
    else content = "{\"jsonrpc\":\"2.0\",\"id\":%d,\"result\":{}}\n";

    int n = snprintf(buffer, sizeof(buffer), content, s->next_msg_id++, params_json);
    
    if(n > 0 && (size_t)n < sizeof(buffer)) {
        int result = s->transport->vtbl->send(s->transport, buffer, (size_t)n, 5000);
        fprintf(stderr, "[S] Sending (%d bytes): %s", result, buffer);
        return result;
    }
    return -1;
}

int mcp_server_run(mcp_server *server) {
    if (!server || !server->transport) return MCP_ERROR;
    if (server->transport->vtbl->open(server->transport, NULL) != 0) return MCP_ERROR;

    for (;;) {
        char msg[MCP_MAX_MESSAGE_BYTES] = { 0 };
        char out[MCP_MAX_RESPONSE_BYTES] = { 0 };
        int res = mcp_server_recv(server, msg, sizeof(msg), -1);
        if (res == MCP_EOF) break;
        if (res == MCP_TIMEOUT) continue;
        if (res < 0) return MCP_ERROR;

        int n = mcp_server_handle_message(server, msg, out, sizeof(out));
        if (n < 0) return MCP_ERROR;
        if (n > 0) {
            int sent = server->transport->vtbl->send(server->transport, out, (size_t)n, MCP_DEFAULT_TIMEOUT_MS);
            if (sent < 0) return MCP_ERROR;
            sent = server->transport->vtbl->send(server->transport, "\n", 1, MCP_DEFAULT_TIMEOUT_MS);
            if (sent < 0) return MCP_ERROR;
            fprintf(stderr, "[S] Sending (%d bytes): %s\n", n, out);
        }
    }

    return 0;
}

mcp_server_state mcp_server_get_state(const mcp_server *server) {
    if (!server) return MCP_SERVER_CLOSING;
    return server->state;
}

static int slice_eq(mcp_json_slice slice, const char *literal) {
    size_t len = strlen(literal);
    return slice.ptr && slice.len == len && strncmp(slice.ptr, literal, len) == 0;
}

static int write_server_error(char *out, size_t out_cap, const mcp_request *req, int code, const char *message) {
    return mcp_rpc_write_error_with_id(out, out_cap, req ? &req->rpc_id : NULL, code, message, NULL);
}

static int appendf(char *out, size_t cap, size_t *used, const char *fmt, ...) {
    if (!out || !used || *used >= cap) return MCP_ERROR;

    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(out + *used, cap - *used, fmt, ap);
    va_end(ap);

    if (n < 0 || (size_t)n >= cap - *used) {
        if (cap > 0) out[0] = '\0';
        return MCP_ERROR;
    }

    *used += (size_t)n;
    return 0;
}

static int copy_slice(char *out, size_t cap, mcp_json_slice slice) {
    if (!out || cap == 0 || !slice.ptr || slice.len >= cap) return MCP_ERROR;
    memcpy(out, slice.ptr, slice.len);
    out[slice.len] = '\0';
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

static int write_tools_list(mcp_server *server, const mcp_request *req, char *out, size_t out_cap) {
    char result[MCP_MAX_RESPONSE_BYTES];
    size_t used = 0;

    if (appendf(result, sizeof(result), &used, "{\"tools\":[") != 0) {
        return write_server_error(out, out_cap, req, MCP_RPC_INTERNAL_ERROR, "tools/list response too large");
    }

    for (size_t i = 0; i < server->tool_count; i++) {
        char name[256];
        char description[512];
        const mcp_tool_entry *tool = &server->tools[i];

        if (mcp_json_escape_string(name, sizeof(name), tool->name) < 0 ||
            mcp_json_escape_string(description, sizeof(description), tool->description ? tool->description : "") < 0) {
            return write_server_error(out, out_cap, req, MCP_RPC_INTERNAL_ERROR, "tool metadata too large");
        }

        if (appendf(result,
                    sizeof(result),
                    &used,
                    "%s{\"name\":\"%s\",\"description\":\"%s\",\"inputSchema\":%s}",
                    i == 0 ? "" : ",",
                    name,
                    description,
                    tool->input_schema_json ? tool->input_schema_json : "{}") != 0) {
            return write_server_error(out, out_cap, req, MCP_RPC_INTERNAL_ERROR, "tools/list response too large");
        }
    }

    if (appendf(result, sizeof(result), &used, "]}") != 0) {
        return write_server_error(out, out_cap, req, MCP_RPC_INTERNAL_ERROR, "tools/list response too large");
    }

    return mcp_rpc_write_result_with_id(out, out_cap, &req->rpc_id, result);
}

static int write_tool_call(mcp_server *server, const mcp_request *req, char *out, size_t out_cap) {
    char params[MCP_SERVER_PARAM_CAP];
    char arguments[MCP_SERVER_PARAM_CAP];
    char result[MCP_SERVER_TOOL_RESULT_CAP];
    jsmntok_t tokens[128];

    if (!req->params_json.ptr || copy_slice(params, sizeof(params), req->params_json) != 0) {
        return write_server_error(out, out_cap, req, MCP_RPC_INVALID_PARAMS, "Missing params");
    }

    int count = mcp_json_parse(params, tokens, 128);
    if (count < 0 || count == 0 || tokens[0].type != JSMN_OBJECT) {
        return write_server_error(out, out_cap, req, MCP_RPC_INVALID_PARAMS, "Invalid params");
    }

    int name_index = mcp_json_get_member(params, tokens, 0, "name");
    if (name_index < 0 || tokens[name_index].type != JSMN_STRING) {
        return write_server_error(out, out_cap, req, MCP_RPC_INVALID_PARAMS, "Missing tool name");
    }

    mcp_json_slice name = mcp_json_get_slice(params, tokens[name_index]);
    int tool_index = find_tool(server, name);
    if (tool_index < 0) {
        return write_server_error(out, out_cap, req, MCP_RPC_INVALID_PARAMS, "Unknown tool");
    }

    int arguments_index = mcp_json_get_member(params, tokens, 0, "arguments");
    if (arguments_index >= 0) {
        if (tokens[arguments_index].type != JSMN_OBJECT ||
            copy_slice(arguments, sizeof(arguments), mcp_json_get_slice(params, tokens[arguments_index])) != 0) {
            return write_server_error(out, out_cap, req, MCP_RPC_INVALID_PARAMS, "Invalid tool arguments");
        }
    } else {
        strcpy(arguments, "{}");
    }

    const mcp_tool_entry *tool = &server->tools[tool_index];
    int tool_rc = tool->callback(req, arguments, result, sizeof(result), tool->userdata);
    if (tool_rc != 0) {
        snprintf(result,
                 sizeof(result),
                 "{\"content\":[{\"type\":\"text\",\"text\":\"tool failed\"}],\"isError\":true}");
    }

    return mcp_rpc_write_result_with_id(out, out_cap, &req->rpc_id, result);
}

static int handle_initialize(mcp_server *server, const mcp_request *req, char *out, size_t out_cap) {
    char name[256];
    char version[128];
    char result[1024];

    if (mcp_json_escape_string(name, sizeof(name), server->name) < 0) {
        return write_server_error(out, out_cap, req, MCP_RPC_INTERNAL_ERROR, "server name too long");
    }
    if (mcp_json_escape_string(version, sizeof(version), server->version) < 0) {
        return write_server_error(out, out_cap, req, MCP_RPC_INTERNAL_ERROR, "server version too long");
    }

    int n = snprintf(result, sizeof(result),
                     "{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{\"tools\":{\"listChanged\":false}},\"serverInfo\":{\"name\":\"%s\",\"version\":\"%s\"}}",
                     name,
                     version);
    if (n < 0 || (size_t)n >= sizeof(result)) {
        return write_server_error(out, out_cap, req, MCP_RPC_INTERNAL_ERROR, "initialize response too large");
    }

    server->state = MCP_SERVER_INITIALIZING;
    return mcp_rpc_write_result_with_id(out, out_cap, &req->rpc_id, result);
}

int mcp_server_handle_message(mcp_server *server, const char *line, char *out, size_t out_cap) {
    if (!server || !line || !out || out_cap == 0) return MCP_ERROR;

    if (is_batch_message(line)) {
        return mcp_rpc_write_error_with_id(out,
                                      out_cap,
                                      NULL,
                                      MCP_RPC_INVALID_REQUEST,
                                      "Batch messages are not supported",
                                      NULL);
    }

    mcp_rpc_message msg;
    int rc = mcp_rpc_decode(line, &msg);
    if (rc != 0) {
        const char *message = (rc == MCP_RPC_PARSE_ERROR) ? "Parse error" : "Invalid Request";
        mcp_rpc_id recovered_id;
        const mcp_rpc_id *error_id = NULL;
        if (mcp_rpc_recover_id(line, &recovered_id) == 0) {
            error_id = &recovered_id;
        }
        return mcp_rpc_write_error_with_id(out, out_cap, error_id, rc, message, NULL);
    }

    if (msg.kind == MCP_RPC_KIND_NOTIFICATION) {
        if (slice_eq(msg.notification.method, MCP_METHOD_INITIALIZED)) {
            server->state = MCP_SERVER_READY;
        }
        return 0;
    }

    if (msg.kind != MCP_RPC_KIND_REQUEST) {
        return mcp_rpc_write_error_with_id(out, out_cap, NULL, MCP_RPC_INVALID_REQUEST, "Invalid Request", NULL);
    }

    const mcp_request *req = &msg.request;
    if (slice_eq(req->method, MCP_METHOD_INITIALIZE)) {
        return handle_initialize(server, req, out, out_cap);
    }
    if (slice_eq(req->method, MCP_METHOD_PING)) {
        return mcp_rpc_write_result_with_id(out, out_cap, &req->rpc_id, "{}");
    }
    if (slice_eq(req->method, MCP_METHOD_TOOLS_LIST)) {
        if (server->state != MCP_SERVER_READY) {
            return write_server_error(out, out_cap, req, MCP_RPC_INVALID_REQUEST, "Server not initialized");
        }
        return write_tools_list(server, req, out, out_cap);
    }
    if (slice_eq(req->method, MCP_METHOD_TOOLS_CALL)) {
        if (server->state != MCP_SERVER_READY) {
            return write_server_error(out, out_cap, req, MCP_RPC_INVALID_REQUEST, "Server not initialized");
        }
        return write_tool_call(server, req, out, out_cap);
    }

    return write_server_error(out, out_cap, req, MCP_RPC_METHOD_NOT_FOUND, "Method not found");
}

mcp_stdio_child mcp_stdio_spawn_server(const char *server_exe) {
    (void)server_exe;
    mcp_server* server; // TODO: remove when implemented execl
    int c2s[2]; // Client -> Server  Pipe fd
    int s2c[2]; // Server -> Client  Pipe fd
    if (pipe(c2s) != 0 || pipe(s2c) != 0) {
        perror("pipe");
        exit(EXIT_FAILURE);
    }

    pid_t pid = fork();
    if (pid < 0) {
        perror("fork"); 
        exit(EXIT_FAILURE);
    }
    
    if (pid == 0) { // child (Server)
        if (!(server = mcp_server_create("stdio"))) { // TODO: move this into the execl
            fprintf(stderr, "Error. Unable to create the server.");
            exit(1);
        }
        
        dup2(c2s[0], STDIN_FILENO);
        dup2(s2c[1], STDOUT_FILENO);

        close(c2s[0]); close(c2s[1]);
        close(s2c[0]); close(s2c[1]);
        
        int rc = mcp_server_run(server); // TODO: should be changed with an execl ...
        mcp_server_destroy(server);
        _exit(rc == 0 ? 0 : 1);
    }

    close(c2s[0]);
    close(s2c[1]);
    
    mcp_stdio_child ch = {
        .to_child_w = c2s[1],
        .from_child_r = s2c[0],
        .pid = pid,
    };

    return ch;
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
    tool->input_schema_json = input_schema_json ? input_schema_json : "{}";
    tool->callback = callback;
    tool->userdata = userdata;
    return 0;
}
