#include "mcp.h"
#include "server_storage.h"
#include "test_report.h"

#include <stdio.h>
#include <string.h>

#define CHECK(expr) do { \
    if (!(expr)) { fprintf(stderr, "failed at line %d: %s\n", __LINE__, #expr); return 1; } \
} while (0)

#define REQUEST "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"tools/call\",\"params\":{" \
                "\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"" MCP_PROTOCOL_VERSION "\"," \
                "\"io.modelcontextprotocol/clientCapabilities\":{}},\"name\":\"inspect\""
#define PREFIX REQUEST ",\"arguments\":{\"value\":"
#define SUFFIX "}}}"

static mcp_server storage;
static char request[MCP_MAX_MESSAGE_BYTES + 2];
static char response[MCP_MAX_RESPONSE_BYTES + 2];

typedef struct {
    int calls;
    int valid;
    size_t padding;
} probe;

static int inspect(const mcp_request *req, const mcp_tool_args *args, char *out, size_t cap, void *data)
{
    probe *state = data;
    state->calls++;
    mcp_json_slice value;
    jsmntype_t type = mcp_tool_get_argument(args, "value", &value);
    const char *object = strstr(request, "{\"value\":");
    if (object) {
        state->valid = req->id == 1 && args->json.ptr == object &&
                       type == JSMN_ARRAY && args->json.len == sizeof("{\"value\":}") - 1 + value.len &&
                       value.ptr == request + sizeof(PREFIX) - 1 &&
                       value.ptr[value.len] == '}';
    } else {
        state->valid = args->json.len == 2 && !memcmp(args->json.ptr, "{}", 2) &&
                       type == JSMN_UNDEFINED && !value.ptr;
    }
    const char result[] = "{\"content\":[]}";
    if (cap < sizeof(result) || state->padding > cap - sizeof(result)) return MCP_ERROR;
    memcpy(out, result, sizeof(result) - 1);
    memset(out + sizeof(result) - 1, ' ', state->padding);
    out[sizeof(result) - 1 + state->padding] = '\0';
    return 0;
}

static int dispatch(void)
{
    return mcp_server_handle_message(&storage, request, response, sizeof(response));
}

static int test_bytes(probe *state)
{
    strcpy(request, PREFIX "[]" SUFFIX);
    int base = dispatch();
    CHECK(base > 0 && state->valid && state->calls == 1);
    state->padding = MCP_MAX_RESPONSE_BYTES - (size_t)base;
    response[MCP_MAX_RESPONSE_BYTES + 1] = '!';
    CHECK(dispatch() == MCP_MAX_RESPONSE_BYTES);
    CHECK(response[MCP_MAX_RESPONSE_BYTES] == '\0' && response[MCP_MAX_RESPONSE_BYTES + 1] == '!');
    state->padding++;
    CHECK(dispatch() > 0 && strstr(response, "\"code\":-32603"));
    state->padding = 0;

    size_t len = strlen(request);
    memset(request + len, ' ', MCP_MAX_MESSAGE_BYTES - len);
    request[MCP_MAX_MESSAGE_BYTES] = '\0';
    CHECK(dispatch() == base && state->calls == 4);
    request[MCP_MAX_MESSAGE_BYTES] = ' ';
    request[MCP_MAX_MESSAGE_BYTES + 1] = '\0';
    CHECK(dispatch() == MCP_ERROR && state->calls == 4);
    strcpy(request, REQUEST "}}");
    CHECK(dispatch() == base && state->valid && state->calls == 5);
    return 0;
}

static int test_parser_limits(probe *state)
{
    /* The empty array already counts as one token. */
    int base = mcp_json_parse(PREFIX "[]" SUFFIX, storage.tokens, MCP_RPC_TOKEN_CAP);
    CHECK(base > 0 && base < MCP_RPC_TOKEN_CAP);
    int calls = state->calls;
    for (int extra = 0; extra <= 1; extra++) {
        int items = MCP_RPC_TOKEN_CAP - base + extra;
        CHECK(sizeof(PREFIX) + 2u * (size_t)items + sizeof(SUFFIX) < sizeof(request));
        strcpy(request, PREFIX "[");
        size_t used = strlen(request);
        for (int i = 0; i < items; i++) {
            if (i) request[used++] = ',';
            request[used++] = '0';
        }
        strcpy(request + used, "]" SUFFIX);
        CHECK(dispatch() > 0);
        CHECK(strstr(response, extra ? "\"error\"" : "\"result\""));
        CHECK(state->calls == calls + 1 && state->valid);
    }

    /* The request, params and arguments objects occupy three levels. */
    calls = state->calls;
    for (int extra = 0; extra <= 1; extra++) {
        int arrays = MCP_JSON_MAX_DEPTH - 3 + extra;
        CHECK(arrays > 0 && sizeof(PREFIX) + 2u * (size_t)arrays + sizeof(SUFFIX) < sizeof(request));
        strcpy(request, PREFIX);
        size_t used = strlen(request);
        memset(request + used, '[', (size_t)arrays);
        used += (size_t)arrays;
        memset(request + used, ']', (size_t)arrays);
        strcpy(request + used + arrays, SUFFIX);
        CHECK(dispatch() > 0);
        CHECK(strstr(response, extra ? "\"error\"" : "\"result\""));
        CHECK(state->calls == calls + 1 && state->valid);
    }

    const char *bad[] = {
        "[0,]", "[0 1]", "[,0]", "[tru]", "[1e]", "[01]", "[.2]", "[false true]",
        "{\"x\":}", "{\"x\"::1}", "{\"x\":1,}", "{\"x\":1 \"y\":2}",
        "\"raw\nline\"", "\"\xc0\x80\"", "\"\xed\xa0\x80\"", "\"\xf4\x90\x80\x80\""
    };
    calls = state->calls;
    for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); i++) {
        snprintf(request, sizeof(request), PREFIX "%s" SUFFIX, bad[i]);
        CHECK(dispatch() > 0 && strstr(response, "\"code\":-32700"));
        CHECK(state->calls == calls);
    }
    strcpy(request, PREFIX "[-3.14e-2,true,false,null,\"[]{}\\\"\",\"é\"]" SUFFIX);
    CHECK(dispatch() > 0 && state->valid && state->calls == calls + 1);
    return 0;
}

static int test_encoder(void)
{
    static mcp_client client = MCP_CLIENT_INIT;
    static char params[MCP_MAX_MESSAGE_BYTES + 1];
    int n = mcp_client_encode(&client, MCP_METHOD_TOOLS_LIST, "{}", request, sizeof(request));
    CHECK(n > 0 && n < MCP_MAX_MESSAGE_BYTES);
    /* Padding counts toward the byte limit even after metadata insertion. */
    int padding = MCP_MAX_MESSAGE_BYTES - n;
    memset(params, ' ', (size_t)padding + 1);
    strcpy(params + padding + 1, "{}");
    CHECK(mcp_client_encode(&client, MCP_METHOD_TOOLS_LIST, params + 1, request, sizeof(request)) == MCP_MAX_MESSAGE_BYTES);
    CHECK(mcp_client_encode(&client, MCP_METHOD_TOOLS_LIST, params, request, sizeof(request)) == MCP_ERROR);
    CHECK(client.next_msg_id == 3);

    n = mcp_client_encode(&client, MCP_METHOD_TOOLS_LIST, "{\"x\":[]}", request, sizeof(request));
    CHECK(n > 0);
    int base = mcp_json_parse(request, storage.tokens, MCP_RPC_TOKEN_CAP);
    CHECK(base > 0 && base < MCP_RPC_TOKEN_CAP);
    for (int extra = 0; extra <= 1; extra++) {
        int items = MCP_RPC_TOKEN_CAP - base + extra;
        CHECK(2u * (size_t)items + 10 <= sizeof(params));
        strcpy(params, "{\"x\":[");
        size_t used = strlen(params);
        for (int i = 0; i < items; i++) {
            if (i) params[used++] = ',';
            params[used++] = '0';
        }
        strcpy(params + used, "]}");
        n = mcp_client_encode(&client, MCP_METHOD_TOOLS_LIST, params, request, sizeof(request));
        CHECK(extra ? n == MCP_ERROR : n > 0);
        if (!extra) CHECK(mcp_json_parse(request, storage.tokens, MCP_RPC_TOKEN_CAP) == MCP_RPC_TOKEN_CAP);
        CHECK(client.next_msg_id == 5);
    }
    return 0;
}

static int run_tests(void)
{
    probe state = {0};
    static mcp_client client = MCP_CLIENT_INIT;
    CHECK(!mcp_server_init(NULL, NULL, NULL));
    CHECK(mcp_server_init(&storage, "static", "1") == &storage);
    CHECK(mcp_server_add_tool(&storage, "inspect", NULL, NULL, inspect, &state) == 0);
    CHECK(!test_bytes(&state));
    CHECK(!test_parser_limits(&state));
    CHECK(!test_encoder());
    mcp_server_destroy(&storage);

    /* Reinitialize the same memory without retaining the old registry. */
    CHECK(mcp_server_init(&storage, NULL, NULL) == &storage);
    CHECK(mcp_client_encode(&client, MCP_METHOD_TOOLS_LIST, NULL, request, sizeof(request)) > 0);
    CHECK(dispatch() > 0 && strstr(response, "\"tools\":[]"));
    static char names[MCP_MAX_TOOLS][24];
    for (size_t i = 0; i < MCP_MAX_TOOLS; i++) {
        snprintf(names[i], sizeof(names[i]), "tool%zu", i);
        CHECK(mcp_server_add_tool(&storage, names[i], NULL, NULL, inspect, &state) == 0);
    }
    CHECK(mcp_server_add_tool(&storage, "overflow", NULL, NULL, inspect, &state) == MCP_ERROR);
    mcp_server_destroy(&storage);
    return 0;
}

int main(void)
{
    return test_report("Memory limits and storage", run_tests());
}
