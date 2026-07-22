#include "mcp.h"

#include <stdio.h>
#include <string.h>

static int write_tool_error(char *result_json, size_t result_cap, const char *message)
{
    char escaped[512];
    if (mcp_json_escape_string(escaped, sizeof(escaped), message) < 0) return -1;

    int n = snprintf(result_json,
                     result_cap,
                     "{\"content\":[{\"type\":\"text\",\"text\":\"%s\"}],\"isError\":true}",
                     escaped);
    return (n >= 0 && (size_t)n < result_cap) ? 0 : -1;
}

static int echo_tool(const mcp_request *req,
                     const char *arguments_json,
                     char *result_json,
                     size_t result_cap,
                     void *userdata)
{
    (void)req;
    (void)userdata;

    if (!arguments_json) {
        return write_tool_error(result_json, result_cap, "missing arguments");
    }

    jsmntok_t tokens[64];
    int count = mcp_json_parse(arguments_json, tokens, 64);
    if (count < 0 || count == 0 || tokens[0].type != JSMN_OBJECT) {
        return write_tool_error(result_json, result_cap, "invalid arguments");
    }

    int text_index = mcp_json_obj_get(arguments_json, tokens, 0, "text");
    if (text_index < 0 || tokens[text_index].type != JSMN_STRING) {
        return write_tool_error(result_json, result_cap, "missing text");
    }

    mcp_json_slice text = mcp_json_slice_from_token(arguments_json, tokens[text_index]);
    char raw[512];
    char escaped[1024];
    if (!text.ptr || text.len >= sizeof(raw)) {
        return write_tool_error(result_json, result_cap, "text too large");
    }

    memcpy(raw, text.ptr, text.len);
    raw[text.len] = '\0';

    if (mcp_json_escape_string(escaped, sizeof(escaped), raw) < 0) {
        return write_tool_error(result_json, result_cap, "text too large");
    }

    int n = snprintf(result_json,
                     result_cap,
                     "{\"content\":[{\"type\":\"text\",\"text\":\"%s\"}],\"isError\":false}",
                     escaped);
    return (n >= 0 && (size_t)n < result_cap) ? 0 : -1;
}

int main(void)
{
    mcp_server *server = mcp_server_create_stdio("mcp-c-lib-echo", "0.1.0");
    if (!server) {
        fprintf(stderr, "failed to create server\n");
        return 1;
    }

    int rc = mcp_server_add_tool(server,
                                 "echo",
                                 "Echoes the provided text.",
                                 "{\"type\":\"object\",\"properties\":{\"text\":{\"type\":\"string\"}},\"required\":[\"text\"],\"additionalProperties\":false}",
                                 echo_tool,
                                 NULL);
    if (rc != 0) {
        fprintf(stderr, "failed to register echo tool\n");
        mcp_server_destroy(server);
        return 1;
    }

    rc = mcp_server_run(server);
    mcp_server_destroy(server);
    return rc == 0 ? 0 : 1;
}
