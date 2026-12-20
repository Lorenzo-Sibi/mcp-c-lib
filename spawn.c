#include "mcp_stdio.h"

#include <unistd.h>

mcp_stdio_child mcp_stdio_spawn_server(const char *server_exe)
{
    const mcp_stdio_child failed = { -1, -1, -1 };
    int requests[2], responses[2];
    if (pipe(requests) < 0) return failed;
    if (pipe(responses) < 0) {
        close(requests[0]);
        close(requests[1]);
        return failed;
    }

    pid_t pid = fork();
    if (pid == 0) { // server process
        close(requests[1]);
        close(responses[0]);
        if (dup2(requests[0], STDIN_FILENO) < 0 ||
            dup2(responses[1], STDOUT_FILENO) < 0) _exit(127);
        if (requests[0] > STDOUT_FILENO) close(requests[0]);
        if (responses[1] > STDOUT_FILENO) close(responses[1]);

        if (server_exe) {
            execl(server_exe, server_exe, (char *)NULL);
            _exit(127);
        }

        mcp_server *server = mcp_server_create_stdio(NULL, NULL);
        int rc = mcp_server_run(server);
        mcp_server_destroy(server);
        _exit(rc == 0 ? 0 : 1);
    }

    close(requests[0]);
    close(responses[1]);
    if (pid < 0) {
        close(requests[1]);
        close(responses[0]);
        return failed;
    }
    return (mcp_stdio_child){ requests[1], responses[0], pid };
}
