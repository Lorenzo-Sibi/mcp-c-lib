#include "mcp_stdio_internal.h"

#include <stdlib.h>
#include <string.h>

#include "rpc_internal.h"
#include "server_storage.h"

mcp_server *mcp_server_create(const char *transport_str)
{
    if (!transport_str || strcmp(transport_str, MCP_TRANSPORT_STDIO) != 0) return NULL;
    return mcp_server_create_stdio(NULL, NULL);
}

mcp_server *mcp_server_create_stdio(const char *name, const char *version)
{
    mcp_server *server = mcp_server_create_core(name, version);
    if (!server) return NULL;
    server->transport = mcp_stdio_create_server_transport();
    if (!server->transport) {
        mcp_server_destroy(server);
        return NULL;
    }
    return server;
}

mcp_client *mcp_client_create(const char *transport_str)
{
    if (!transport_str || strcmp(transport_str, MCP_TRANSPORT_STDIO) != 0) return NULL;
    mcp_client *client = malloc(sizeof(*client));
    if (!client) return NULL;
    client->next_msg_id = 1;
    client->transport = mcp_stdio_create_client_transport();
    if (!client->transport) {
        free(client);
        return NULL;
    }
    return client;
}

void mcp_client_destroy(mcp_client *client)
{
    if (!client) return;
    if (client->transport) {
        client->transport->vtbl->close(client->transport);
        free(client->transport);
    }
    free(client);
}

/* Encoders reserve an extra byte here so the stdio delimiter fits in place. */
static int send_line(mcp_transport *t, char *message, int length)
{
    if (length < 0 || !t || !t->vtbl || !t->vtbl->send) return MCP_ERROR;
    message[length] = '\n';
    message[length + 1] = '\0';
    return t->vtbl->send(t, message, (size_t)length + 1, MCP_DEFAULT_TIMEOUT_MS);
}

int mcp_client_send(mcp_client *client, const char *method, const char *params_json)
{
    if (!client || !client->transport) return MCP_ERROR;
    char buffer[MCP_STDIO_SEND_CAP];
    int n = mcp_client_encode(client, method, params_json, buffer, sizeof(buffer) - 1);
    return send_line(client->transport, buffer, n);
}

int mcp_server_send(mcp_server *server, const char *method, const char *params_json)
{
    if (!server || server->in_callback || !server->transport || !method ||
        strncmp(method, "notifications/", 14) != 0) return MCP_ERROR;
    char buffer[MCP_STDIO_SEND_CAP];
    size_t cap = sizeof(buffer) - 1;
    if (cap > MCP_MAX_RESPONSE_BYTES + 1u) cap = MCP_MAX_RESPONSE_BYTES + 1u;
    int n = mcp_rpc_write_notification(buffer, cap, method, params_json, server->tokens);
    return send_line(server->transport, buffer, n);
}

static int recv_line(mcp_transport *t, char *out, size_t cap, int timeout_ms)
{
    if (!t || !t->vtbl || !t->vtbl->recv_line || !out || cap == 0) return MCP_ERROR;
    return t->vtbl->recv_line(t, out, cap, timeout_ms);
}

int mcp_client_recv(mcp_client *client, char *out, size_t cap, int timeout_ms)
{
    return client ? recv_line(client->transport, out, cap, timeout_ms) : MCP_ERROR;
}

int mcp_server_recv(mcp_server *server, char *out, size_t cap, int timeout_ms)
{
    return server && !server->in_callback ? recv_line(server->transport, out, cap, timeout_ms) : MCP_ERROR;
}

int mcp_server_run_with_buffer(mcp_server *server, char *out, size_t cap)
{
    if (!server || server->in_callback || !server->transport || !out || cap < 3) return MCP_ERROR;
    mcp_transport *t = server->transport;
    if (t->vtbl->open(t, NULL) != 0) return MCP_ERROR;

    for (;;) {
        const char *msg;
        int received = mcp_stdio_read_frame(t, &msg, -1);
        if (received == MCP_EOF) return 0;
        if (received == MCP_TIMEOUT || received == MCP_FRAME_REJECTED) continue;
        if (received < 0) return MCP_ERROR;

        int n = mcp_server_handle_message(server, msg, out, cap - 1);
        if (n < 0) return MCP_ERROR;
        if (n > 0 && send_line(t, out, n) != n + 1) return MCP_ERROR;
    }
}

int mcp_server_run(mcp_server *server)
{
    if (!server || !server->transport) return MCP_ERROR;
    char *out = malloc(MCP_MAX_RESPONSE_BYTES + 2u);
    if (!out) return MCP_ERROR;
    int rc = mcp_server_run_with_buffer(server, out, MCP_MAX_RESPONSE_BYTES + 2u);
    free(out);
    return rc;
}
