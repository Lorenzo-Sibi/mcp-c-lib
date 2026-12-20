#ifndef MCP_STDIO_H
#define MCP_STDIO_H

#include <sys/types.h>
#include "mcp.h"

#define MCP_TRANSPORT_STDIO "stdio"

/* Stdio constructors own their transport. The caller owns the returned
 * server or client and must release it with the matching destroy function. */
mcp_server *mcp_server_create(const char *transport_str);
mcp_server *mcp_server_create_stdio(const char *name, const char *version);
/* Both recv functions return MCP_FRAME_REJECTED after consuming a bad or
 * oversized line. The next receive starts at the next message. */
int mcp_server_recv(mcp_server *server, char *out, size_t cap, int timeout_ms);
int mcp_server_send(mcp_server *server, const char *method, const char *params_json);
int mcp_server_run(mcp_server *server);
/* Reuse the supplied output buffer. Reserve two bytes for LF and NUL. */
int mcp_server_run_with_buffer(mcp_server *server, char *out, size_t cap);

mcp_client *mcp_client_create(const char *transport_str);
void mcp_client_destroy(mcp_client *client);
int mcp_client_send(mcp_client *client, const char *method, const char *params_json);
int mcp_client_recv(mcp_client *client, char *out, size_t cap, int timeout_ms);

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
