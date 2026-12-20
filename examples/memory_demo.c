#include "mcp.h"
#include "server_storage.h"

#include <stdio.h>

static int read_counter(const mcp_request *request, const mcp_tool_args *args,
                        char *result, size_t cap, void *userdata)
{
    (void)request;
    (void)args;
    const unsigned int *counter = userdata;
    int n = snprintf(result, cap, "{\"content\":[{\"type\":\"text\",\"text\":\"%u\"}]}", *counter);
    return n >= 0 && (size_t)n < cap ? 0 : MCP_ERROR;
}

int main(void)
{
    static mcp_client client = MCP_CLIENT_INIT;
    static mcp_server storage;
    static char request[512], response[512];
    mcp_server *server = mcp_server_init(&storage, "counter", "1");
    if (!server) return 1;

    unsigned int count = 42;
    int rc = mcp_server_add_tool(server, "read_counter", "Read the counter",
                                 "{\"type\":\"object\",\"additionalProperties\":false}",
                                 read_counter, &count);
    if (rc == 0) {
        rc = mcp_client_encode(&client, MCP_METHOD_TOOLS_CALL, "{\"name\":\"read_counter\"}",
                               request, sizeof(request));
    }
    if (rc > 0) rc = mcp_server_handle_message(server, request, response, sizeof(response));
    if (rc > 0) puts(response);
    mcp_server_destroy(server);
    return rc > 0 ? 0 : 1;
}
