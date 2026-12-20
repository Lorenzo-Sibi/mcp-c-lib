#include "server.h"
#include "status.h"
#include "test_report.h"

#include <stdio.h>
#include <string.h>

#define VERSION "\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\""
#define CAPS "\"io.modelcontextprotocol/clientCapabilities\":{}"
#define META "\"_meta\":{" VERSION "," CAPS "}"
#define REQUEST(method, params) \
    "{\"jsonrpc\":\"2.0\",\"id\":\"test-7\",\"method\":\"" method "\",\"params\":" params "}"
#define CALL REQUEST("tools/call", "{\"name\":\"echo\",\"arguments\":{\"text\":\"hello\"}," META "}")
#define CHECK(expr) do { \
    if (!(expr)) { fprintf(stderr, "failed at line %d: %s\n", __LINE__, #expr); return 1; } \
} while (0)

static int echo_tool(const mcp_request *req, const mcp_tool_args *args, char *out, size_t cap, void *userdata)
{
    int *calls = userdata;
    (*calls)++;
    if (req->rpc_id.type != MCP_RPC_ID_STRING || args->json.len != sizeof("{\"text\":\"hello\"}") - 1 ||
        memcmp(args->json.ptr, "{\"text\":\"hello\"}", args->json.len)) return -1;
    int n = snprintf(out, cap, "{\"content\":[{\"type\":\"text\",\"text\":\"hello\"}],"
                               "\"_meta\":{\"example/flag\":true},\"resultType\":\"complete\"}");
    return n >= 0 && (size_t)n < cap ? 0 : -1;
}

static int check_reply(mcp_server *server, const char *request, char *out, size_t cap,
                       const char *expected)
{
    int n = mcp_server_handle_message(server, request, out, cap);
    if (n <= 0 || (size_t)n != strlen(out) || !strstr(out, expected)) {
        fprintf(stderr, "expected %s for %s, got %s\n", expected, request, n > 0 ? out : "(none)");
        return 1;
    }
    jsmntok_t tokens[128];
    CHECK(mcp_json_parse(out, tokens, 128) > 0);
    int result = mcp_json_get_member(out, tokens, 0, "result");
    int error = mcp_json_get_member(out, tokens, 0, "error");
    CHECK((result >= 0) != (error >= 0));
    if (result >= 0) {
        int type = mcp_json_get_member(out, tokens, result, "resultType");
        int meta = mcp_json_get_member(out, tokens, result, "_meta");
        CHECK(type >= 0 && mcp_json_match_token(out, tokens[type], "complete"));
        CHECK(mcp_json_get_member(out, tokens, meta, "io.modelcontextprotocol/serverInfo") >= 0);
    }
    return 0;
}

static int test_dispatch(mcp_server *server, int *calls)
{
    char out[2048];
    CHECK(mcp_server_get_state(server) == MCP_SERVER_READY);
    CHECK(mcp_server_add_tool(server, "echo", "Echo text", "{\"type\":\"object\"}", echo_tool, calls) == 0);

    /* The first message may invoke a tool directly. */
    CHECK(!check_reply(server, CALL, out, sizeof(out), "\"text\":\"hello\""));
    CHECK(strstr(out, "\"id\":\"test-7\""));
    CHECK(strstr(out, "\"example/flag\":true"));
    CHECK(!strstr(strstr(out, "\"resultType\"") + 1, "\"resultType\""));
    CHECK(!strstr(strstr(out, "\"_meta\"") + 1, "\"_meta\""));
    CHECK(!strstr(out, "ttlMs"));
    CHECK(*calls == 1);

    CHECK(!check_reply(server, REQUEST("tools/list", "{" META "}"), out, sizeof(out),
                       "\"tools\":[{\"name\":\"echo\""));
    CHECK(strstr(out, "\"description\":\"Echo text\""));
    CHECK(strstr(out, "\"inputSchema\":{\"type\":\"object\"}"));
    CHECK(strstr(out, "\"ttlMs\":0") && strstr(out, "\"cacheScope\":\"private\""));

    CHECK(!check_reply(server, REQUEST("server/discover", "{" META "}"), out, sizeof(out),
                       "\"supportedVersions\":[\"2026-07-28\"]"));
    CHECK(strstr(out, "\"capabilities\":{\"tools\":"));
    CHECK(strstr(out, "\"name\":\"test\\\"server\",\"version\":\"1.2.3\""));
    CHECK(strstr(out, "\"ttlMs\":0") && strstr(out, "\"cacheScope\":\"private\""));

    const char *bad_requests[] = {
        "{\"jsonrpc\":\"2.0\",\"id\":\"test-7\",\"method\":\"tools/list\"}",
        REQUEST("tools/list", "null"),
        REQUEST("tools/list", "{\"_meta\":[]}"),
        REQUEST("tools/list", "{\"_meta\":{" VERSION "}}"),
        REQUEST("tools/list", "{\"_meta\":{" CAPS "}}"),
        REQUEST("server/discover", "{\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":42," CAPS "}}"),
        REQUEST("tools/call", "{\"name\":\"echo\",\"_meta\":{" VERSION ",\"io.modelcontextprotocol/clientCapabilities\":[]}}"),
        REQUEST("tools/call", "{\"name\":\"unknown\"," META "}"),
        REQUEST("tools/call", "{\"name\":\"echo\",\"arguments\":[]," META "}"),
        REQUEST("tools/call", "{\"name\":\"echo\",\"arguments\":{" META "}}")
    };
    for (size_t i = 0; i < sizeof(bad_requests) / sizeof(bad_requests[0]); i++) {
        CHECK(!check_reply(server, bad_requests[i], out, sizeof(out), "\"code\":-32602"));
        CHECK(strstr(out, "\"id\":\"test-7\""));
    }

    CHECK(!check_reply(server, REQUEST("tools/call", "{\"name\":\"echo\",\"_meta\":{" CAPS ","
          "\"io.modelcontextprotocol/protocolVersion\":\"2025-11-25\"}}"),
          out, sizeof(out), "\"code\":-32022"));
    CHECK(strstr(out, "\"supported\":[\"2026-07-28\"]"));
    CHECK(strstr(out, "\"requested\":\"2025-11-25\""));
    CHECK(strstr(out, "\"id\":\"test-7\""));
    CHECK(*calls == 1);

    CHECK(!check_reply(server, REQUEST("initialize", "{}"), out, sizeof(out), "\"code\":-32602"));
    CHECK(strstr(out, "2026-07-28"));
    CHECK(!check_reply(server, REQUEST("initialize", "{" META "}"), out, sizeof(out), "\"code\":-32601"));
    CHECK(!check_reply(server, REQUEST("ping", "{" META "}"), out, sizeof(out), "\"code\":-32601"));
    CHECK(!check_reply(server, REQUEST("unknown/method", "{" META "}"), out, sizeof(out), "\"code\":-32601"));
    CHECK(mcp_server_handle_message(server, "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}",
                                    out, sizeof(out)) == 0);
    CHECK(mcp_server_handle_message(server, "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/cancelled\","
                                    "\"params\":{\"requestId\":1}}", out, sizeof(out)) == 0);
    CHECK(!check_reply(server, REQUEST("tools/call", "{\"name\":\"echo\"," META "}"),
                       out, sizeof(out), "\"isError\":true"));
    CHECK(*calls == 2);
    CHECK(!check_reply(server, CALL, out, sizeof(out), "\"text\":\"hello\""));
    CHECK(*calls == 3);

    CHECK(!check_reply(server, "[" CALL "]", out, sizeof(out), "\"code\":-32600"));
    CHECK(!strstr(out, "\"id\":"));
    CHECK(!check_reply(server, "{\"jsonrpc\":\"2.0\",\"id\":9,\"method\":", out, sizeof(out), "\"code\":-32700"));
    CHECK(strstr(out, "\"id\":9"));
    CHECK(mcp_server_handle_message(server, CALL, out, 8) == MCP_ERROR);
    CHECK(!check_reply(server, REQUEST("tools/list", "{" META "}"), out, 160, "\"code\":-32603"));
    return 0;
}

static int run_tests(void)
{
    int calls = 0;
    mcp_server *server = mcp_server_create_core("test\"server", "1.2.3");
    CHECK(server);
    int rc = test_dispatch(server, &calls);
    mcp_server_destroy(server);
    return rc;
}

int main(void)
{
    return test_report("Server dispatch", run_tests());
}
