#include "server_storage.h"

#include <stdlib.h>

/* Keep heap references out of the objects needed by mcp_server_init. */
static void release_server(mcp_server *server)
{
    if (server->transport) {
        server->transport->vtbl->close(server->transport);
        free(server->transport);
    }
    free(server);
}

mcp_server *mcp_server_create_core(const char *name, const char *version)
{
    mcp_server *server = malloc(sizeof(*server));
    if (!server) return NULL;
    if (!mcp_server_init(server, name, version)) {
        free(server);
        return NULL;
    }
    server->release = release_server;
    return server;
}
