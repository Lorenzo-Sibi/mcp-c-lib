#include "mcp_stdio.h"
#include "test_report.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#define CHECK(expr) do { \
    if (!(expr)) { fprintf(stderr, "failed at line %d: %s\n", __LINE__, #expr); return 1; } \
} while (0)

static int capture(mcp_transport *transport, const char *data, size_t len, int timeout_ms)
{
    (void)timeout_ms;
    if (len >= 1024) return MCP_ERROR;
    char *line = transport->impl;
    memcpy(line, data, len);
    line[len] = '\0';
    return (int)len;
}

static int test_client_metadata(void)
{
    char line[1024];
    const mcp_transport_vtbl vtbl = {.send = capture};
    mcp_transport transport = {.vtbl = &vtbl, .impl = line};
    mcp_client client = {.transport = &transport, .next_msg_id = 1};
    CHECK(mcp_client_send(&client, MCP_METHOD_TOOLS_CALL,
          "{\"name\":\"echo\",\"arguments\":{\"text\":\"hello\"},\"_meta\":{\"progressToken\":9}}") > 0);
    CHECK(strstr(line, "\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\""));
    CHECK(strstr(line, "\"io.modelcontextprotocol/clientCapabilities\":{}"));
    CHECK(strstr(line, "\"io.modelcontextprotocol/clientInfo\":{"));
    CHECK(strstr(line, "\"progressToken\":9"));
    CHECK(strstr(line, "\"arguments\":{\"text\":\"hello\"}"));
    CHECK(strstr(line, "\"_meta\"") && !strstr(strstr(line, "\"_meta\"") + 1, "\"_meta\""));
    CHECK(line[strlen(line) - 1] == '\n');

    CHECK(mcp_client_send(&client, MCP_METHOD_TOOLS_LIST, "{\"_meta\":{"
          "\"io.modelcontextprotocol/clientCapabilities\":{\"elicitation\":{}},"
          "\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\","
          "\"io.modelcontextprotocol/clientInfo\":{\"name\":\"mine\",\"version\":\"1\"}}}") > 0);
    CHECK(strstr(line, "\"elicitation\":{}") && strstr(line, "\"name\":\"mine\""));
    CHECK(!strstr(line, "mcp-c-lib") && !strstr(line, "clientCapabilities\":{}"));

    CHECK(mcp_client_send(&client, MCP_METHOD_CANCELLED, "{\"requestId\":2}") > 0);
    CHECK(!strstr(line, "\"id\":") && !strstr(line, "\"_meta\""));
    CHECK(strstr(line, "\"method\":\"notifications/cancelled\""));
    CHECK(mcp_client_send(&client, MCP_METHOD_TOOLS_LIST, "[]") == MCP_ERROR);
    CHECK(mcp_client_send(&client, MCP_METHOD_TOOLS_LIST, "{\"_meta\":true}") == MCP_ERROR);
    CHECK(mcp_client_send(&client, MCP_METHOD_TOOLS_LIST, "{\"_meta\":{"
          "\"io.modelcontextprotocol/protocolVersion\":\"2025-11-25\"}}") == MCP_ERROR);
    CHECK(client.next_msg_id == 3);
    return 0;
}

static int test_stdio_frames(void)
{
    int pipe_fds[2];
    CHECK(pipe(pipe_fds) == 0);
    int input = pipe_fds[0], output = pipe_fds[1];
    int original = fcntl(input, F_GETFL);
    CHECK(original >= 0);
    mcp_client *client = mcp_client_create(MCP_TRANSPORT_STDIO);
    CHECK(client);
    mcp_transport *t = client->transport;
    CHECK(t->vtbl == mcp_stdio_get_transport_vtbl());
    mcp_stdio_bind_fds(t, input, output, 0, 0);
    CHECK(t->vtbl->open(t, NULL) == 0);

    char line[32];
    CHECK(write(output, "abc", 3) == 3);
    CHECK(mcp_client_recv(client, line, sizeof(line), 0) == MCP_TIMEOUT);
    CHECK(write(output, "\ndef\n", 5) == 5);
    CHECK(mcp_client_recv(client, line, 4, 100) == MCP_FRAME_REJECTED);
    CHECK(mcp_client_recv(client, line, sizeof(line), 100) == 4);
    CHECK(strcmp(line, "def\n") == 0);

    /* Never pass the tail of an oversized frame to the next decode. */
    char chunk[256];
    memset(chunk, 'a', sizeof(chunk));
    for (size_t i = 0; i < MCP_MAX_RESPONSE_BYTES; i += sizeof(chunk)) {
        size_t count = MCP_MAX_RESPONSE_BYTES - i;
        if (count > sizeof(chunk)) count = sizeof(chunk);
        CHECK(write(output, chunk, count) == (ssize_t)count);
        CHECK(mcp_client_recv(client, line, sizeof(line), 0) == MCP_TIMEOUT);
    }
    CHECK(write(output, "x", 1) == 1);
    CHECK(mcp_client_recv(client, line, sizeof(line), 0) == MCP_TIMEOUT);
    CHECK(write(output, "\nok\n", 4) == 4);
    CHECK(mcp_client_recv(client, line, sizeof(line), 100) == MCP_FRAME_REJECTED);
    CHECK(mcp_client_recv(client, line, sizeof(line), 100) == 3);
    CHECK(strcmp(line, "ok\n") == 0);
    CHECK(write(output, "ab\0cd\n", 6) == 6);
    CHECK(mcp_client_recv(client, line, sizeof(line), 100) == MCP_FRAME_REJECTED);
    CHECK(write(output, "ok\n", 3) == 3);
    CHECK(mcp_client_recv(client, line, 4, 100) == 3);
    CHECK(strcmp(line, "ok\n") == 0);

    mcp_client_destroy(client);
    CHECK(fcntl(input, F_GETFL) == original);
    CHECK(write(output, "a", 1) == 1);
    close(input);
    close(output);
    return 0;
}

static int test_detached_handles(void)
{
    char out[16];
    mcp_server *server = mcp_server_create_core(NULL, NULL);
    CHECK(server);
    CHECK(mcp_server_run(server) == MCP_ERROR);
    CHECK(mcp_server_run_with_buffer(server, out, sizeof(out)) == MCP_ERROR);
    CHECK(mcp_server_send(server, "notifications/progress", NULL) == MCP_ERROR);
    CHECK(mcp_server_recv(server, out, sizeof(out), 0) == MCP_ERROR);
    mcp_server_destroy(server);

    mcp_client client = MCP_CLIENT_INIT;
    CHECK(mcp_client_send(&client, MCP_METHOD_TOOLS_LIST, NULL) == MCP_ERROR);
    CHECK(client.next_msg_id == 1);
    CHECK(mcp_client_recv(&client, out, sizeof(out), 0) == MCP_ERROR);
    return 0;
}

static int test_round_trip(mcp_client *client)
{
    char msg[1024];
    CHECK(client->transport->vtbl->open(client->transport, NULL) == 0);
    CHECK(mcp_client_send(client, MCP_METHOD_SERVER_DISCOVER, NULL) > 0);
    CHECK(mcp_client_recv(client, msg, sizeof(msg), 5000) > 0);
    CHECK(strstr(msg, "\"id\":1") && strstr(msg, "\"supportedVersions\":[\"2026-07-28\"]"));
    CHECK(mcp_client_send(client, MCP_METHOD_CANCELLED, "{\"requestId\":1}") > 0);
    CHECK(mcp_client_send(client, MCP_METHOD_TOOLS_LIST, "{}") > 0);
    CHECK(mcp_client_recv(client, msg, sizeof(msg), 5000) > 0);
    CHECK(strstr(msg, "\"id\":2") && strstr(msg, "\"tools\":[]"));
    CHECK(strstr(msg, "\"resultType\":\"complete\""));
    return 0;
}

static int run_tests(void)
{
    CHECK(test_client_metadata() == 0);
    CHECK(test_stdio_frames() == 0);
    CHECK(test_detached_handles() == 0);
    mcp_stdio_child ch = mcp_stdio_spawn_server(NULL);
    if (ch.pid < 0) return 1;
    mcp_client *client = mcp_client_create(MCP_TRANSPORT_STDIO);
    CHECK(client);
    mcp_stdio_bind_fds(client->transport, ch.from_child_r, ch.to_child_w, 1, 1);
    int rc = test_round_trip(client);
    mcp_client_destroy(client);

    int status;
    CHECK(waitpid(ch.pid, &status, 0) == ch.pid);
    CHECK(WIFEXITED(status) && WEXITSTATUS(status) == 0);
    return rc;
}

int main(void)
{
    return test_report("Stdio client", run_tests());
}
