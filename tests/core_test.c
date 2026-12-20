#include "mcp.h"
#include "test_report.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { fprintf(stderr, "failed at line %d: %s\n", __LINE__, #expr); return 1; } \
} while (0)

static int count_calls(const mcp_request *request, const mcp_tool_args *args,
                       char *result, size_t cap, void *userdata)
{
    int *count = userdata;
    if (request->id != 1 || args->json.len != sizeof("{\"channel\":3}") - 1 ||
        memcmp(args->json.ptr, "{\"channel\":3}", args->json.len)) return MCP_ERROR;
    (*count)++;
    int n = snprintf(result, cap, "{\"content\":[{\"type\":\"text\",\"text\":\"42\"}]}");
    return n >= 0 && (size_t)n < cap ? 0 : MCP_ERROR;
}

static int test_memory(mcp_server *server)
{
    mcp_client client = MCP_CLIENT_INIT;
    char request[512], response[512];
    int calls = 0;
    CHECK(mcp_server_add_tool(server, "count", NULL, NULL, count_calls, &calls) == 0);
    const char *params = "{\"name\":\"count\",\"arguments\":{\"channel\":3}}";
    int n = mcp_client_encode(&client, MCP_METHOD_TOOLS_CALL, params, request, sizeof(request));
    CHECK(n > 0 && (size_t)n == strlen(request));
    CHECK(!strpbrk(request, "\r\n"));
    CHECK(strstr(request, "\"id\":1"));
    n = mcp_server_handle_message(server, request, response, sizeof(response));
    CHECK(n > 0 && (size_t)n == strlen(response) && calls == 1);
    CHECK(!strpbrk(response, "\r\n"));
    CHECK(strstr(response, "\"id\":1") && strstr(response, "\"text\":\"42\""));

    n = mcp_client_encode(&client, MCP_METHOD_CANCELLED, "{\"requestId\":1}", request, sizeof(request));
    CHECK(n > 0 && (size_t)n == strlen(request));
    CHECK(!strpbrk(request, "\r\n") && !strstr(request, "\"id\":"));
    CHECK(mcp_server_handle_message(server, request, response, sizeof(response)) == 0);
    CHECK(mcp_client_encode(&client, MCP_METHOD_TOOLS_LIST, NULL, request, sizeof(request)) > 0);
    CHECK(mcp_server_handle_message(server, request, response, sizeof(response)) > 0);
    CHECK(strstr(response, "\"id\":2") && strstr(response, "\"name\":\"count\""));
    return 0;
}

static int test_capacity(void)
{
    mcp_client client = MCP_CLIENT_INIT;
    mcp_client other = MCP_CLIENT_INIT;
    char request[512], copy[512];
    int n = mcp_client_encode(&client, MCP_METHOD_SERVER_DISCOVER, NULL, request, sizeof(request));
    CHECK(n > 0 && (size_t)n < sizeof(copy) - 1);
    CHECK(mcp_client_encode(&other, MCP_METHOD_SERVER_DISCOVER, NULL, copy, 0) == MCP_ERROR);
    CHECK(mcp_client_encode(&other, MCP_METHOD_SERVER_DISCOVER, NULL, copy, (size_t)n) == MCP_ERROR);
    CHECK(other.next_msg_id == 1);
    copy[n + 1] = 'x';
    CHECK(mcp_client_encode(&other, MCP_METHOD_SERVER_DISCOVER, NULL, copy, (size_t)n + 1) == n);
    CHECK(strcmp(copy, request) == 0 && copy[n + 1] == 'x');
    CHECK(other.next_msg_id == 2);
    return 0;
}

static int run_tests(void)
{
    CHECK(test_capacity() == 0);
    mcp_server *server = mcp_server_create_core(NULL, NULL);
    CHECK(server);
    int rc = test_memory(server);
    mcp_server_destroy(server);
    return rc;
}

int main(void)
{
    return test_report("In-memory core", run_tests());
}
