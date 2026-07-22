#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

static int assert_true(int condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "%s\n", message);
        return 1;
    }
    return 0;
}

static int assert_contains(const char *haystack, const char *needle, const char *message)
{
    if (!strstr(haystack, needle)) {
        fprintf(stderr, "%s: expected '%s' in '%s'\n", message, needle, haystack);
        return 1;
    }
    return 0;
}

static int assert_jsonrpc_stdout_line(const char *line)
{
    return assert_true(strncmp(line, "{\"jsonrpc\":\"2.0\"", strlen("{\"jsonrpc\":\"2.0\"")) == 0,
                       "expected stdout line to start with a JSON-RPC object");
}

static int wait_readable(int fd, int timeout_ms)
{
    struct pollfd pfd;
    pfd.fd = fd;
    pfd.events = POLLIN;
    pfd.revents = 0;
    return poll(&pfd, 1, timeout_ms);
}

static int write_all(int fd, const char *data)
{
    size_t len = strlen(data);
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, data + off, len - off);
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        off += (size_t)n;
    }
    return 0;
}

static int read_line(int fd, char *out, size_t cap)
{
    size_t used = 0;
    while (used + 1 < cap) {
        int ready = wait_readable(fd, 5000);
        if (ready <= 0) return -1;

        char ch;
        ssize_t n = read(fd, &ch, 1);
        if (n == 0) break;
        if (n < 0) {
            if (errno == EINTR) continue;
            return -1;
        }

        out[used++] = ch;
        if (ch == '\n') break;
    }
    out[used] = '\0';
    return (int)used;
}

static pid_t spawn_echo_server(int *to_child_w, int *from_child_r)
{
    int c2s[2];
    int s2c[2];
    if (pipe(c2s) != 0 || pipe(s2c) != 0) return -1;

    pid_t pid = fork();
    if (pid < 0) return -1;

    if (pid == 0) {
        dup2(c2s[0], STDIN_FILENO);
        dup2(s2c[1], STDOUT_FILENO);

        close(c2s[0]);
        close(c2s[1]);
        close(s2c[0]);
        close(s2c[1]);

        execl("./bin/echo_server", "./bin/echo_server", (char *)NULL);
        _exit(127);
    }

    close(c2s[0]);
    close(s2c[1]);
    *to_child_w = c2s[1];
    *from_child_r = s2c[0];
    return pid;
}

static int test_echo_server_over_stdio(void)
{
    int to_child = -1;
    int from_child = -1;
    char line[4096];
    int rc = 0;

    pid_t pid = spawn_echo_server(&to_child, &from_child);
    if (assert_true(pid > 0, "expected echo server process")) return 1;

    rc |= assert_true(write_all(to_child, "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\",\"params\":{\"protocolVersion\":\"2025-11-25\",\"capabilities\":{},\"clientInfo\":{\"name\":\"e2e\",\"version\":\"0\"}}}\n") == 0,
                      "expected initialize write");
    rc |= assert_true(read_line(from_child, line, sizeof(line)) > 0, "expected initialize response");
    rc |= assert_jsonrpc_stdout_line(line);
    rc |= assert_contains(line, "\"id\":1", "expected initialize id");
    rc |= assert_contains(line, "\"protocolVersion\":\"2025-11-25\"", "expected protocol version");

    rc |= assert_true(write_all(to_child, "{\"jsonrpc\":\"2.0\",\"method\":\"notifications/initialized\"}\n") == 0,
                      "expected initialized write");

    rc |= assert_true(write_all(to_child, "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\"}\n") == 0,
                      "expected tools/list write");
    rc |= assert_true(read_line(from_child, line, sizeof(line)) > 0, "expected tools/list response");
    rc |= assert_jsonrpc_stdout_line(line);
    rc |= assert_contains(line, "\"id\":2", "expected tools/list id");
    rc |= assert_contains(line, "\"name\":\"echo\"", "expected echo tool");

    rc |= assert_true(write_all(to_child, "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":\"echo\",\"arguments\":{\"text\":\"hello\"}}}\n") == 0,
                      "expected tools/call write");
    rc |= assert_true(read_line(from_child, line, sizeof(line)) > 0, "expected tools/call response");
    rc |= assert_jsonrpc_stdout_line(line);
    rc |= assert_contains(line, "\"id\":3", "expected tools/call id");
    rc |= assert_contains(line, "\"text\":\"hello\"", "expected echoed text");
    rc |= assert_contains(line, "\"isError\":false", "expected successful tool result");

    close(to_child);
    close(from_child);

    int status = 0;
    waitpid(pid, &status, 0);
    rc |= assert_true(WIFEXITED(status) && WEXITSTATUS(status) == 0, "expected echo server clean exit");

    return rc;
}

int main(void)
{
    if (test_echo_server_over_stdio()) return 1;
    printf("e2e stdio tests passed\n");
    return 0;
}
