#ifndef MCP_STDIO_H
#define MCP_STDIO_H

#include <sys/types.h>
#include "transport.h"
#include "status.h"

#define MCP_TRANSPORT_STDIO "stdio"

const mcp_transport_vtbl *mcp_stdio_get_transport_vtbl(void);
mcp_transport *mcp_stdio_create_client_transport(void);
mcp_transport *mcp_stdio_create_server_transport(void);
/* Bind before open. Only descriptors explicitly marked as owned are closed. */
void mcp_stdio_bind_fds(mcp_transport *t, int in_fd, int out_fd, int owns_in, int owns_out);

typedef struct {
    int to_child_w;
    int from_child_r;
    pid_t pid;
} mcp_stdio_child;

/* NULL starts the built-in server. A path starts that executable instead.
 * A negative pid indicates that the pipes or child could not be created. */
mcp_stdio_child mcp_stdio_spawn_server(const char *server_exe);

#endif
