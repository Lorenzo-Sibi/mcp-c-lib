#include "server.h"

#include <stdio.h>
#include <string.h>

static int assert_true(int condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "%s\n", message);
        return 1;
    }
    return 0;
}

static int assert_contains(const char *haystack, const char *needle, const char *message)
{
    if (!strstr(haystack, needle)) {
        fprintf(stderr, "%s: expected '%s' in '%s'\n", message, needle, haystack);
        return 1;
    }
    return 0;
}

static int initialize_server(mcp_server *server)
{
    char out[4096];
    int n = mcp_server_handle_message(server,
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{},\"clientInfo\":{\"name\":\"test\",\"version\":\"0\"}}}",
        out,
        sizeof(out));
    if (assert_true(n > 0, "expected initialize response")) return 1;

    n = mcp_server_handle_message(server,
        "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}",
        out,
        sizeof(out));
    if (assert_true(n == 0, "expected initialized notification to produce no response")) return 1;
    return 0;
}

static int echo_tool(const mcp_request *req,
                     const char *arguments_json,
                     char *result_json,
                     size_t result_cap,
                     void *userdata)
{
    (void)req;
    (void)userdata;

    if (!arguments_json || !strstr(arguments_json, "\"text\":\"hello\"")) {
        return snprintf(result_json, result_cap,
                        "{\"content\":[{\"type\":\"text\",\"text\":\"missing text\"}],\"isError\":true}") < (int)result_cap ? -1 : -1;
    }

    return snprintf(result_json,
                    result_cap,
                    "{\"content\":[{\"type\":\"text\",\"text\":\"hello\"}],\"isError\":false}") < (int)result_cap ? 0 : -1;
}

static int register_echo_tool(mcp_server *server)
{
    static const char *echo_schema =
        "{\"type\":\"object\",\"properties\":{\"text\":{\"type\":\"string\"}},\"required\":[\"text\"],\"additionalProperties\":false}";

    return mcp_server_add_tool(server,
                               "echo",
                               "Echoes the provided text.",
                               echo_schema,
                               echo_tool,
                               NULL);
}

static int test_tools_list_before_initialize_fails(void)
{
    char out[4096];
    mcp_server *server = mcp_server_create_stdio("mcp-c-lib-test", "0.1.0");
    if (assert_true(server != NULL, "expected server allocation")) return 1;

    int n = mcp_server_handle_message(server,
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/list\"}",
        out,
        sizeof(out));

    int rc = 0;
    rc |= assert_true(n > 0, "expected tools/list error response");
    rc |= assert_contains(out, "\"id\":1", "expected matching id");
    rc |= assert_contains(out, "\"error\"", "expected error response");
    mcp_server_destroy(server);
    return rc;
}

static int test_initialize_returns_protocol_and_capabilities(void)
{
    char out[4096];
    mcp_server *server = mcp_server_create_stdio("mcp-c-lib-test", "0.1.0");
    if (assert_true(server != NULL, "expected server allocation")) return 1;

    int n = mcp_server_handle_message(server,
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{},\"clientInfo\":{\"name\":\"test\",\"version\":\"0\"}}}",
        out,
        sizeof(out));

    int rc = 0;
    rc |= assert_true(n > 0, "expected initialize response");
    rc |= assert_contains(out, "\"jsonrpc\":\"2.0\"", "expected jsonrpc version");
    rc |= assert_contains(out, "\"id\":1", "expected matching id");
    rc |= assert_contains(out, "\"protocolVersion\":\"2025-11-25\"", "expected protocol version");
    rc |= assert_contains(out, "\"serverInfo\":{\"name\":\"mcp-c-lib-test\",\"version\":\"0.1.0\"}", "expected server info");
    rc |= assert_contains(out, "\"tools\":{\"listChanged\":false}", "expected tools capability");

    mcp_server_destroy(server);
    return rc;
}

static int test_initialized_notification_moves_to_ready(void)
{
    mcp_server *server = mcp_server_create_stdio("mcp-c-lib-test", "0.1.0");
    if (assert_true(server != NULL, "expected server allocation")) return 1;

    int rc = initialize_server(server);
    rc |= assert_true(mcp_server_get_state(server) == MCP_SERVER_READY, "expected ready server state");

    mcp_server_destroy(server);
    return rc;
}

static int test_ping_returns_empty_result(void)
{
    char out[4096];
    mcp_server *server = mcp_server_create_stdio("mcp-c-lib-test", "0.1.0");
    if (assert_true(server != NULL, "expected server allocation")) return 1;
    if (initialize_server(server)) {
        mcp_server_destroy(server);
        return 1;
    }

    int n = mcp_server_handle_message(server,
        "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"ping\"}",
        out,
        sizeof(out));

    int rc = 0;
    rc |= assert_true(n > 0, "expected ping response");
    rc |= assert_contains(out, "\"id\":2", "expected matching id");
    rc |= assert_contains(out, "\"result\":{}", "expected empty result");

    mcp_server_destroy(server);
    return rc;
}

static int test_ping_preserves_string_id(void)
{
    char out[4096];
    mcp_server *server = mcp_server_create_stdio("mcp-c-lib-test", "0.1.0");
    if (assert_true(server != NULL, "expected server allocation")) return 1;
    if (initialize_server(server)) {
        mcp_server_destroy(server);
        return 1;
    }

    int n = mcp_server_handle_message(server,
        "{\"jsonrpc\":\"2.0\",\"id\":\"req-2\",\"method\":\"ping\"}",
        out,
        sizeof(out));

    int rc = 0;
    rc |= assert_true(n > 0, "expected ping response");
    rc |= assert_contains(out, "\"id\":\"req-2\"", "expected matching string id");
    rc |= assert_contains(out, "\"result\":{}", "expected empty result");

    mcp_server_destroy(server);
    return rc;
}

static int test_unknown_method_returns_method_not_found(void)
{
    char out[4096];
    mcp_server *server = mcp_server_create_stdio("mcp-c-lib-test", "0.1.0");
    if (assert_true(server != NULL, "expected server allocation")) return 1;
    if (initialize_server(server)) {
        mcp_server_destroy(server);
        return 1;
    }

    int n = mcp_server_handle_message(server,
        "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"unknown/method\"}",
        out,
        sizeof(out));

    int rc = 0;
    rc |= assert_true(n > 0, "expected unknown method response");
    rc |= assert_contains(out, "\"id\":3", "expected matching id");
    rc |= assert_contains(out, "\"code\":-32601", "expected method not found");

    mcp_server_destroy(server);
    return rc;
}

static int test_batch_request_returns_explicit_invalid_request(void)
{
    char out[4096];
    mcp_server *server = mcp_server_create_stdio("mcp-c-lib-test", "0.1.0");
    if (assert_true(server != NULL, "expected server allocation")) return 1;

    int n = mcp_server_handle_message(server,
        "[{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"ping\"}]",
        out,
        sizeof(out));

    int rc = 0;
    rc |= assert_true(n > 0, "expected batch rejection response");
    rc |= assert_contains(out, "\"id\":null", "expected null id for unsupported batch");
    rc |= assert_contains(out, "\"code\":-32600", "expected invalid request code");
    rc |= assert_contains(out, "Batch messages are not supported", "expected explicit batch rejection");

    mcp_server_destroy(server);
    return rc;
}

static int test_parse_error_preserves_recoverable_numeric_id(void)
{
    char out[4096];
    mcp_server *server = mcp_server_create_stdio("mcp-c-lib-test", "0.1.0");
    if (assert_true(server != NULL, "expected server allocation")) return 1;

    int n = mcp_server_handle_message(server,
        "{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":",
        out,
        sizeof(out));

    int rc = 0;
    rc |= assert_true(n > 0, "expected parse error response");
    rc |= assert_contains(out, "\"id\":9", "expected recovered numeric id");
    rc |= assert_contains(out, "\"code\":-32700", "expected parse error code");

    mcp_server_destroy(server);
    return rc;
}

static int test_tools_list_includes_registered_echo(void)
{
    char out[4096];
    mcp_server *server = mcp_server_create_stdio("mcp-c-lib-test", "0.1.0");
    if (assert_true(server != NULL, "expected server allocation")) return 1;
    if (assert_true(register_echo_tool(server) == 0, "expected echo registration")) {
        mcp_server_destroy(server);
        return 1;
    }
    if (initialize_server(server)) {
        mcp_server_destroy(server);
        return 1;
    }

    int n = mcp_server_handle_message(server,
        "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/list\"}",
        out,
        sizeof(out));

    int rc = 0;
    rc |= assert_true(n > 0, "expected tools/list response");
    rc |= assert_contains(out, "\"tools\":[", "expected tools array");
    rc |= assert_contains(out, "\"name\":\"echo\"", "expected echo tool name");
    rc |= assert_contains(out, "\"description\":\"Echoes the provided text.\"", "expected echo tool description");
    rc |= assert_contains(out, "\"inputSchema\":{\"type\":\"object\"", "expected echo input schema");

    mcp_server_destroy(server);
    return rc;
}

static int test_tools_call_invokes_echo(void)
{
    char out[4096];
    mcp_server *server = mcp_server_create_stdio("mcp-c-lib-test", "0.1.0");
    if (assert_true(server != NULL, "expected server allocation")) return 1;
    if (assert_true(register_echo_tool(server) == 0, "expected echo registration")) {
        mcp_server_destroy(server);
        return 1;
    }
    if (initialize_server(server)) {
        mcp_server_destroy(server);
        return 1;
    }

    int n = mcp_server_handle_message(server,
        "{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"tools/call\",\"params\":{\"name\":\"echo\",\"arguments\":{\"text\":\"hello\"}}}",
        out,
        sizeof(out));

    int rc = 0;
    rc |= assert_true(n > 0, "expected tools/call response");
    rc |= assert_contains(out, "\"id\":5", "expected matching id");
    rc |= assert_contains(out, "\"content\":[{\"type\":\"text\",\"text\":\"hello\"}]", "expected echo text content");
    rc |= assert_contains(out, "\"isError\":false", "expected successful tool result");

    mcp_server_destroy(server);
    return rc;
}

static int test_tools_call_unknown_tool_fails(void)
{
    char out[4096];
    mcp_server *server = mcp_server_create_stdio("mcp-c-lib-test", "0.1.0");
    if (assert_true(server != NULL, "expected server allocation")) return 1;
    if (initialize_server(server)) {
        mcp_server_destroy(server);
        return 1;
    }

    int n = mcp_server_handle_message(server,
        "{\"jsonrpc\":\"2.0\",\"id\":6,\"method\":\"tools/call\",\"params\":{\"name\":\"missing\",\"arguments\":{\"text\":\"hello\"}}}",
        out,
        sizeof(out));

    int rc = 0;
    rc |= assert_true(n > 0, "expected unknown tool response");
    rc |= assert_contains(out, "\"id\":6", "expected matching id");
    rc |= assert_contains(out, "\"code\":-32602", "expected invalid params");

    mcp_server_destroy(server);
    return rc;
}

int main(void)
{
    if (test_tools_list_before_initialize_fails()) return 1;
    if (test_initialize_returns_protocol_and_capabilities()) return 1;
    if (test_initialized_notification_moves_to_ready()) return 1;
    if (test_ping_returns_empty_result()) return 1;
    if (test_ping_preserves_string_id()) return 1;
    if (test_unknown_method_returns_method_not_found()) return 1;
    if (test_batch_request_returns_explicit_invalid_request()) return 1;
    if (test_parse_error_preserves_recoverable_numeric_id()) return 1;
    if (test_tools_list_includes_registered_echo()) return 1;
    if (test_tools_call_invokes_echo()) return 1;
    if (test_tools_call_unknown_tool_fails()) return 1;

    printf("server dispatch tests passed\n");
    return 0;
}
