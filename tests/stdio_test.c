#include "mcp.h"

#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>

static int send_raw(mcp_client *client, const char *line)
{
    return client->transport->vtbl->send(client->transport, line, strlen(line), 5000);
}

static int test_ping_round_trip(void) {
    int rc = 0;
    char msg[1024] = {0};

    mcp_stdio_child ch = mcp_stdio_spawn_server(NULL);
    mcp_client* client = mcp_client_create("stdio");
    if (!client) {
        fprintf(stderr, "client allocation failed\n");
        return 1;
    }

    mcp_stdio_bind_fds(client->transport, ch.from_child_r, ch.to_child_w, 1, 1);
    if (client->transport->vtbl->open(client->transport, NULL) != 0) {
        fprintf(stderr, "transport open failed\n");
        rc = 1;
        goto cleanup_client;
    }

    if (send_raw(client, "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{},\"clientInfo\":{\"name\":\"stdio-test\",\"version\":\"0\"}}}\n") <= 0) {
        fprintf(stderr, "initialize send failed\n");
        rc = 1;
        goto cleanup_transport;
    }

    if (mcp_client_recv(client, msg, sizeof(msg), 5000) <= 0) {
        fprintf(stderr, "initialize recv failed\n");
        rc = 1;
        goto cleanup_transport;
    }

    if (strstr(msg, "\"id\":1") == NULL ||
        strstr(msg, "\"protocolVersion\":\"2025-11-25\"") == NULL) {
        fprintf(stderr, "unexpected initialize response: %s\n", msg);
        rc = 1;
        goto cleanup_transport;
    }

    if (send_raw(client, "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n") <= 0) {
        fprintf(stderr, "initialized notification send failed\n");
        rc = 1;
        goto cleanup_transport;
    }

    if (send_raw(client, "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"ping\"}\n") <= 0) {
        fprintf(stderr, "ping send failed\n");
        rc = 1;
        goto cleanup_transport;
    }

    memset(msg, 0, sizeof(msg));
    if (mcp_client_recv(client, msg, sizeof(msg), 5000) <= 0) {
        fprintf(stderr, "ping recv failed\n");
        rc = 1;
        goto cleanup_transport;
    }

    if (strstr(msg, "\"id\":2") == NULL ||
        strstr(msg, "\"result\":{}") == NULL) {
        fprintf(stderr, "unexpected ping response: %s\n", msg);
        rc = 1;
    }

cleanup_transport:
    client->transport->vtbl->close(client->transport);

cleanup_client:
    mcp_client_destroy(client);

    int status = 0;
    waitpid(ch.pid, &status, 0);
    if (!WIFEXITED(status)) {
        fprintf(stderr, "server did not exit cleanly\n");
        rc = 1;
    }

    return rc;
}

#define CHECK(expr) do { \
    if (!(expr)) { fprintf(stderr, "failed at line %d: %s\n", __LINE__, #expr); return 1; } \
} while (0)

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

int main(void) {
    if (test_stdio_frames()) return 1;
    if (test_ping_round_trip() != 0) {
        fprintf(stderr, "test_ping_round_trip failed\n");
        return 1;
    }

    printf("ping round trip succeeded\n");
    return 0;
}
