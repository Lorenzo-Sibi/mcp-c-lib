#include "mcp.h"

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

    stdio_child ch = mcp_spawn_server(NULL);
    mcp_client* client = mcp_client_create("stdio");
    if (!client) {
        fprintf(stderr, "client allocation failed\n");
        return 1;
    }

    mcp_transport_stdio_bind_fds(client->transport, ch.from_chlid_r, ch.to_child_w, 1, 1);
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

int main(void) {
    if (test_ping_round_trip() != 0) {
        fprintf(stderr, "test_ping_round_trip failed\n");
        return 1;
    }

    printf("ping round trip succeeded\n");
    return 0;
}
