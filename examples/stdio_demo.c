#include "mcp.h"

#include <stdio.h>
#include <sys/wait.h>
#include <unistd.h>

int main(void) {
    mcp_stdio_child ch = mcp_stdio_spawn_server(NULL);

    mcp_client* client = mcp_client_create("stdio");
    if (!client) {
        fprintf(stderr, "failed to create client\n");
        return 1;
    }

    char msg[256];

    mcp_stdio_bind_fds(client->transport, ch.from_child_r, ch.to_child_w, 1, 1);
    if (client->transport->vtbl->open(client->transport, NULL) != 0) {
        fprintf(stderr, "transport open failed\n");
        return 1;
    }

    mcp_client_send(client, "ping", NULL);
    sleep(2);
    mcp_client_recv(client, msg, sizeof(msg), 5000);

    client->transport->vtbl->close(client->transport);

    int status;
    waitpid(ch.pid, &status, 0);
    if (WIFEXITED(status)) {
        fprintf(stderr, "[C] Server process exited with code %d\n", WEXITSTATUS(status));
    }

    mcp_client_destroy(client);
    return 0;
}
