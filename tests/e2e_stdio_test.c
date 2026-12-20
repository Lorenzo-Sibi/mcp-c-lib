#include "mcp_stdio.h"
#include "test_report.h"

#include <errno.h>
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

#define META "\"_meta\":{\"io.modelcontextprotocol/protocolVersion\":\"2026-07-28\"," \
             "\"io.modelcontextprotocol/clientCapabilities\":{}}"

static int test_echo_server_over_stdio(const char *path)
{
    mcp_stdio_child child = mcp_stdio_spawn_server(path);
    int to_child = child.to_child_w;
    int from_child = child.from_child_r;
    char line[4096];
    int rc = 0;

    if (assert_true(child.pid > 0, "expected echo server process")) return 1;

    /* A full payload followed by LF must work, even across multiple reads.
     * The same request one byte over the limit must be discarded entirely. */
    static char frame[MCP_MAX_MESSAGE_BYTES + 3];
    const char probe[] = "{\"jsonrpc\":\"2.0\",\"id\":70,\"method\":\"tools/list\",\"params\":{" META "}}";
    if (sizeof(probe) > MCP_MAX_MESSAGE_BYTES) return 1;
    memset(frame, ' ', sizeof(frame));
    memcpy(frame, probe, sizeof(probe) - 1);
    frame[MCP_MAX_MESSAGE_BYTES] = '\n';
    frame[MCP_MAX_MESSAGE_BYTES + 1] = '\0';
    rc |= assert_true(write_all(to_child, frame) == 0, "expected full-size request write");
    rc |= assert_true(read_line(from_child, line, sizeof(line)) > 0, "expected full-size reply");
    rc |= assert_contains(line, "\"id\":70", "expected full-size request id");
    rc |= assert_contains(line, "\"result\":", "expected successful full-size request");
    frame[MCP_MAX_MESSAGE_BYTES] = ' ';
    frame[MCP_MAX_MESSAGE_BYTES + 1] = '\n';
    frame[MCP_MAX_MESSAGE_BYTES + 2] = '\0';
    rc |= assert_true(write_all(to_child, frame) == 0, "expected oversized request write");

    rc |= assert_true(write_all(to_child, "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"server/discover\","
                                           "\"params\":{" META "}}\n") == 0, "expected discovery write");
    rc |= assert_true(read_line(from_child, line, sizeof(line)) > 0, "expected discovery response");
    rc |= assert_jsonrpc_stdout_line(line);
    rc |= assert_contains(line, "\"id\":1", "expected discovery id");
    rc |= assert_contains(line, "\"supportedVersions\":[\"2026-07-28\"]", "expected protocol version");
    rc |= assert_contains(line, "\"resultType\":\"complete\"", "expected complete result");

    rc |= assert_true(write_all(to_child, "{\"jsonrpc\":\"2.0\",\"id\":2,\"method\":\"tools/list\","
                                           "\"params\":{" META "}}\n") == 0, "expected tools/list write");
    rc |= assert_true(read_line(from_child, line, sizeof(line)) > 0, "expected tools/list response");
    rc |= assert_jsonrpc_stdout_line(line);
    rc |= assert_contains(line, "\"id\":2", "expected tools/list id");
    rc |= assert_contains(line, "\"name\":\"echo\"", "expected echo tool");

    rc |= assert_true(write_all(to_child, "{\"jsonrpc\":\"2.0\",\"id\":3,\"method\":\"tools/call\",\"params\":{\"name\":\"echo\",\"arguments\":{\"text\":\"hello\"}," META "}}\n") == 0,
                      "expected tools/call write");
    rc |= assert_true(read_line(from_child, line, sizeof(line)) > 0, "expected tools/call response");
    rc |= assert_jsonrpc_stdout_line(line);
    rc |= assert_contains(line, "\"id\":3", "expected tools/call id");
    rc |= assert_contains(line, "\"text\":\"hello\"", "expected echoed text");
    rc |= assert_contains(line, "\"isError\":false", "expected successful tool result");

    rc |= assert_contains(line, "\"resultType\":\"complete\"", "expected tool result type");
    rc |= assert_contains(line, "\"io.modelcontextprotocol/serverInfo\"", "expected server identity");

    rc |= assert_true(write_all(to_child, "{\"jsonrpc\":\"2.0\",\"id\":4,\"method\":\"tools/call\","
                                           "\"params\":{" META ",\"name\":\"echo\","
                                           "\"arguments\":{\"text\":\"hello\\n\\\"MCP\\\"\"}}}\n") == 0,
                      "expected escaped echo write");
    rc |= assert_true(read_line(from_child, line, sizeof(line)) > 0, "expected escaped echo reply");
    rc |= assert_contains(line, "\"text\":\"hello\\n\\\"MCP\\\"\"", "expected exactly one escaping pass");

    close(to_child);
    close(from_child);

    int status = 0;
    rc |= assert_true(waitpid(child.pid, &status, 0) == child.pid, "expected child exit");
    rc |= assert_true(WIFEXITED(status) && WEXITSTATUS(status) == 0, "expected echo server clean exit");

    return rc;
}

int main(int argc, char **argv)
{
    const char *path = argc > 1 ? argv[1] : "./bin/echo_server";
    return test_report("Stdio end-to-end", test_echo_server_over_stdio(path));
}
