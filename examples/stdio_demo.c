#include "mcp_stdio.h"

#include <stdio.h>
#include <sys/wait.h>

int main(void)
{
    mcp_stdio_child ch = mcp_stdio_spawn_server(NULL);
    if (ch.pid < 0) return 1;
    mcp_client *client = mcp_client_create(MCP_TRANSPORT_STDIO);
    if (!client) return 1;
    mcp_stdio_bind_fds(client->transport, ch.from_child_r, ch.to_child_w, 1, 1);

    char msg[1024];
    int ok = client->transport->vtbl->open(client->transport, NULL) == 0 &&
             mcp_client_send(client, MCP_METHOD_SERVER_DISCOVER, NULL) > 0 &&
             mcp_client_recv(client, msg, sizeof(msg), MCP_DEFAULT_TIMEOUT_MS) > 0;
    if (ok) fputs(msg, stdout);
    mcp_client_destroy(client);

    int status;
    if (waitpid(ch.pid, &status, 0) != ch.pid) return 1;
    return ok && WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : 1;
}
