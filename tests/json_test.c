#include "json.h"
#include "rpc.h"
#include "test_report.h"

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

static int assert_slice_eq(mcp_json_slice slice, const char *expected, const char *message)
{
    size_t expected_len = strlen(expected);
    if (slice.len != expected_len || strncmp(slice.ptr, expected, expected_len) != 0) {
        fprintf(stderr, "%s: expected '%s', got '%.*s'\n",
                message,
                expected,
                (int)slice.len,
                slice.ptr ? slice.ptr : "");
        return 1;
    }
    return 0;
}

static int test_find_top_level_field(void)
{
    const char *json = "{\"jsonrpc\":\"2.0\",\"id\":1,\"params\":{\"text\":\"hello\"}}";
    jsmntok_t tokens[32];
    int count = mcp_json_parse(json, tokens, 32);
    if (assert_true(count > 0, "expected valid JSON to parse")) return 1;

    int params = mcp_json_get_member(json, tokens, 0, "params");
    if (assert_true(params > 0, "expected params field to be found")) return 1;
    if (assert_true(tokens[params].type == JSMN_OBJECT, "expected params to be an object")) return 1;

    return 0;
}

static int test_extract_raw_object_slice(void)
{
    const char *json = "{\"jsonrpc\":\"2.0\",\"id\":1,\"params\":{\"text\":\"hello\"}}";
    jsmntok_t tokens[32];
    int count = mcp_json_parse(json, tokens, 32);
    if (assert_true(count > 0, "expected valid JSON to parse")) return 1;

    int params = mcp_json_get_member(json, tokens, 0, "params");
    if (assert_true(params > 0, "expected params field to be found")) return 1;

    mcp_json_slice slice = mcp_json_get_slice(json, tokens[params]);
    return assert_slice_eq(slice, "{\"text\":\"hello\"}", "expected raw params object slice");
}

static int test_escape_string_quotes_and_backslash(void)
{
    char control[7];
    if (assert_true(mcp_json_escape_string(control, sizeof(control), "\001") == 6 &&
                    !strcmp(control, "\\u0001"), "expected escaped control byte")) return 1;
    if (assert_true(mcp_json_escape_string(control, 6, "\001") < 0, "expected capacity check")) return 1;
    char out[64];
    int n = mcp_json_escape_string(out, sizeof(out), "a\"b\\c");
    if (assert_true(n > 0, "expected string escaping to succeed")) return 1;
    if (strcmp(out, "a\\\"b\\\\c") != 0) {
        fprintf(stderr, "unexpected escaped string: %s\n", out);
        return 1;
    }
    return 0;
}

static int test_reject_malformed_json(void)
{
    jsmntok_t tokens[8];
    if (assert_true(mcp_json_parse("{}{}", tokens, 8) < 0, "expected a single root")) return 1;
    if (assert_true(mcp_json_parse("{\"_meta\":}", tokens, 8) < 0, "expected a metadata value")) return 1;
    int count = mcp_json_parse("{\"jsonrpc\":\"2.0\"", tokens, 8);
    return assert_true(count < 0, "expected malformed JSON to fail");
}

static int test_decode_request_with_numeric_id(void)
{
    mcp_rpc_message msg;
    int rc = mcp_rpc_decode("{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"tools/list\"}", &msg);
    if (assert_true(rc == 0, "expected request decode to succeed")) return 1;
    if (assert_true(msg.kind == MCP_RPC_KIND_REQUEST, "expected request kind")) return 1;
    if (assert_true(msg.request.has_id, "expected request id")) return 1;
    if (assert_true(msg.request.id == 7, "expected request id 7")) return 1;
    if (assert_slice_eq(msg.request.method, "tools/list", "expected tools/list method")) return 1;
    return 0;
}

static int test_decode_request_with_string_id(void)
{
    mcp_rpc_message msg;
    int rc = mcp_rpc_decode("{\"jsonrpc\":\"2.0\",\"id\":\"req-7\",\"method\":\"tools/list\"}", &msg);
    if (assert_true(rc == 0, "expected string id request decode to succeed")) return 1;
    if (assert_true(msg.kind == MCP_RPC_KIND_REQUEST, "expected request kind")) return 1;
    if (assert_true(msg.request.has_id, "expected request id")) return 1;
    if (assert_true(msg.request.rpc_id.type == MCP_RPC_ID_STRING, "expected string id type")) return 1;
    if (assert_slice_eq(msg.request.rpc_id.string, "req-7", "expected string request id")) return 1;
    if (assert_slice_eq(msg.request.method, "tools/list", "expected tools/list method")) return 1;
    return 0;
}

static int test_decode_notification_without_id(void)
{
    mcp_rpc_message msg;
    int rc = mcp_rpc_decode("{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\"}", &msg);
    if (assert_true(rc == 0, "expected notification decode to succeed")) return 1;
    if (assert_true(msg.kind == MCP_RPC_KIND_NOTIFICATION, "expected notification kind")) return 1;
    if (assert_slice_eq(msg.notification.method, "notifications/cancelled", "expected cancelled notification")) return 1;
    return 0;
}

static int test_reject_null_id_request(void)
{
    mcp_rpc_message msg;
    int rc = mcp_rpc_decode("{\"jsonrpc\":\"2.0\",\"id\":null,\"method\":\"tools/list\"}", &msg);
    return assert_true(rc == MCP_RPC_INVALID_REQUEST, "expected null id to be rejected");
}

static int test_write_result_response(void)
{
    char out[128];
    int n = mcp_rpc_write_result(out, sizeof(out), 7, NULL);
    if (assert_true(n > 0, "expected result write to succeed")) return 1;
    if (strcmp(out, "{\"jsonrpc\":\"2.0\",\"id\":7,\"result\":{\"resultType\":\"complete\"}}") != 0) {
        fprintf(stderr, "unexpected result response: %s\n", out);
        return 1;
    }
    return 0;
}

static int test_write_result_response_with_string_id(void)
{
    char out[128];
    mcp_rpc_id id;
    id.type = MCP_RPC_ID_STRING;
    id.number = 0;
    id.string.ptr = "req-7";
    id.string.len = strlen("req-7");

    int n = mcp_rpc_write_result_with_id(out, sizeof(out), &id, "{\"resultType\":\"complete\"}");
    if (assert_true(n > 0, "expected string id result write to succeed")) return 1;
    if (strcmp(out, "{\"jsonrpc\":\"2.0\",\"id\":\"req-7\",\"result\":{\"resultType\":\"complete\"}}") != 0) {
        fprintf(stderr, "unexpected string id result response: %s\n", out);
        return 1;
    }
    return 0;
}

static int test_write_error_without_id(void)
{
    char out[192];
    int n = mcp_rpc_write_error(out, sizeof(out), 0, 0, MCP_RPC_PARSE_ERROR, "Parse error", NULL);
    if (assert_true(n > 0, "expected error write to succeed")) return 1;
    if (strstr(out, "\"id\":") != NULL) {
        fprintf(stderr, "expected omitted id in error response: %s\n", out);
        return 1;
    }
    if (strstr(out, "\"code\":-32700") == NULL) {
        fprintf(stderr, "expected parse error code in response: %s\n", out);
        return 1;
    }
    return 0;
}

static int test_write_result_rejects_tiny_buffer(void)
{
    char tiny[8];
    int n = mcp_rpc_write_result(tiny, sizeof(tiny), 1, "{}");
    return assert_true(n < 0, "expected tiny result buffer to fail");
}

static int test_write_error_rejects_tiny_buffer(void)
{
    char tiny[8];
    int n = mcp_rpc_write_error(tiny, sizeof(tiny), 1, 1, MCP_RPC_INTERNAL_ERROR, "Internal error", NULL);
    return assert_true(n < 0, "expected tiny error buffer to fail");
}

static int run_tests(void)
{
    if (test_find_top_level_field()) return 1;
    if (test_extract_raw_object_slice()) return 1;
    if (test_escape_string_quotes_and_backslash()) return 1;
    if (test_reject_malformed_json()) return 1;
    if (test_decode_request_with_numeric_id()) return 1;
    if (test_decode_request_with_string_id()) return 1;
    if (test_decode_notification_without_id()) return 1;
    if (test_reject_null_id_request()) return 1;
    if (test_write_result_response()) return 1;
    if (test_write_result_response_with_string_id()) return 1;
    if (test_write_error_without_id()) return 1;
    if (test_write_result_rejects_tiny_buffer()) return 1;
    if (test_write_error_rejects_tiny_buffer()) return 1;

    return 0;
}

int main(void)
{
    return test_report("JSON and JSON-RPC", run_tests());
}
