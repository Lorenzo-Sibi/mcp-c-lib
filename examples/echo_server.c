#include "mcp_stdio.h"

#include <stdio.h>

static int echo_tool(const mcp_request *req,
                     const mcp_tool_args *args,
                     char *result_json,
                     size_t result_cap,
                     void *userdata)
{
    (void)req;
    (void)userdata;

    mcp_json_slice text;
    if (mcp_tool_get_argument(args, "text", &text) != JSMN_STRING) {
        int n = snprintf(result_json, result_cap,
                         "{\"content\":[{\"type\":\"text\",\"text\":\"missing text\"}],\"isError\":true}");
        return (n >= 0 && (size_t)n < result_cap) ? 0 : -1;
    }

    /* jsmn returns the original JSON string contents, including any escapes. */
    int n = snprintf(result_json,
                     result_cap,
                     "{\"content\":[{\"type\":\"text\",\"text\":\"%.*s\"}],\"isError\":false}",
                     (int)text.len, text.ptr);
    return (n >= 0 && (size_t)n < result_cap) ? 0 : -1;
}

int main(void)
{
    mcp_server *server = mcp_server_create_stdio("mcp-c-lib-echo", NULL);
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
