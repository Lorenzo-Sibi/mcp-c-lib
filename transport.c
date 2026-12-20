// Author: Lorenzo Sibi

#include "mcp_stdio_internal.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

/* Descriptor ownership and buffering are private to the POSIX adapter. */
typedef struct {
    mcp_transport base;
    int in_fd, out_fd;
    int owns_in, owns_out;
    int in_flags, out_flags;
    char *rx_buf;
    size_t rx_cap, rx_start, rx_len, rx_checked;
    int discarding;
} stdio_transport;

static int wait_fd(int fd, short events, int timeout_ms)
{
    struct pollfd pfd = { fd, events, 0 };
    int r;
    do {
        r = poll(&pfd, 1, timeout_ms);
    } while (r < 0 && errno == EINTR);
    if (r < 0) return MCP_ERROR;
    if (r == 0) return MCP_TIMEOUT;
    return 0;
}

static int set_nonblock(int fd, int *saved_flags)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return MCP_ERROR;
    if (!(flags & O_NONBLOCK)) {
        if (fcntl(fd, F_SETFL, flags | O_NONBLOCK) < 0) return MCP_ERROR;
        *saved_flags = flags;
    }
    return 0;
}

static void release_fd(int fd, int owned, int saved_flags)
{
    if (fd < 0) return;
    if (owned) close(fd);
    else if (saved_flags >= 0) fcntl(fd, F_SETFL, saved_flags);
}

static int stdio_close(mcp_transport *t)
{
    if (!t || !t->impl) return MCP_ERROR;
    stdio_transport *s = t->impl;
    if (s->in_fd == s->out_fd) {
        release_fd(s->in_fd, s->owns_in || s->owns_out, s->in_flags);
    } else {
        release_fd(s->in_fd, s->owns_in, s->in_flags);
        release_fd(s->out_fd, s->owns_out, s->out_flags);
    }
    s->in_fd = s->out_fd = -1;
    s->in_flags = s->out_flags = -1;
    s->owns_in = s->owns_out = 0;
    free(s->rx_buf);
    s->rx_buf = NULL;
    s->rx_start = s->rx_len = s->rx_checked = 0;
    s->discarding = 0;
    return 0;
}

static int stdio_open(mcp_transport *t, const char *endpoint)
{
    (void)endpoint;
    if (!t || !t->impl) return MCP_ERROR;
    stdio_transport *s = t->impl;
    if (s->rx_buf) return 0;
    if (s->in_fd < 0) s->in_fd = STDIN_FILENO;
    if (s->out_fd < 0) s->out_fd = STDOUT_FILENO;
    s->rx_buf = malloc(s->rx_cap);
    if (!s->rx_buf || set_nonblock(s->in_fd, &s->in_flags) != 0 ||
        set_nonblock(s->out_fd, &s->out_flags) != 0) {
        stdio_close(t);
        return MCP_ERROR;
    }
    return 0;
}

static int stdio_send(mcp_transport *t, const char *data, size_t len, int timeout_ms)
{
    if (!t || !t->impl || !data) return MCP_ERROR;
    stdio_transport *s = t->impl;
    if (s->out_fd < 0) return MCP_ERROR;
    size_t off = 0;
    while (off < len) {
        int rc = wait_fd(s->out_fd, POLLOUT, timeout_ms);
        if (rc != 0) return rc;
        ssize_t n = write(s->out_fd, data + off, len - off);
        if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (n <= 0) return MCP_ERROR;
        off += (size_t)n;
    }
    return (int)off;
}

int mcp_stdio_read_frame(mcp_transport *t, const char **line, int timeout_ms)
{
    if (!t || !line || t->vtbl != mcp_stdio_get_transport_vtbl() || !t->impl) return MCP_ERROR;
    stdio_transport *s = t->impl;
    if (!s->rx_buf) return MCP_ERROR;

    const size_t capacity = s->rx_cap;
    for (;;) {
        char *start = s->rx_buf + s->rx_start;
        char *end = memchr(start + s->rx_checked, '\n', s->rx_len - s->rx_checked);
        if (end) {
            size_t len = (size_t)(end - start) + 1;
            int rejected = s->discarding || memchr(start, '\0', len) != NULL;
            s->discarding = 0;
            s->rx_start += len;
            s->rx_len -= len;
            s->rx_checked = 0;
            if (rejected) return MCP_FRAME_REJECTED;
            *end = '\0';
            *line = start;
            return (int)len;
        }

        /* Keep unread lines in place until the next read needs space. */
        if (s->rx_len == capacity) {
            s->rx_len = 0;
            s->discarding = 1;
        } else if (s->rx_start && s->rx_len) {
            memmove(s->rx_buf, start, s->rx_len);
        }
        s->rx_start = 0;
        s->rx_checked = s->rx_len;
        int rc = wait_fd(s->in_fd, POLLIN, timeout_ms);
        if (rc != 0) return rc;
        ssize_t n = read(s->in_fd, s->rx_buf + s->rx_len, capacity - s->rx_len);
        if (n < 0 && (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)) continue;
        if (n < 0) return MCP_ERROR;
        if (n == 0) {
            int partial = s->rx_len || s->discarding;
            s->rx_len = s->rx_checked = 0;
            s->discarding = 0;
            return partial ? MCP_ERROR : MCP_EOF;
        }
        s->rx_len += (size_t)n;
    }
}

static int stdio_recv_line(mcp_transport *t, char *out, size_t cap, int timeout_ms)
{
    if (!out || !cap) return MCP_ERROR;
    const char *line;
    int n = mcp_stdio_read_frame(t, &line, timeout_ms);
    if (n <= 0) return n;
    if ((size_t)n >= cap) return MCP_FRAME_REJECTED;
    memcpy(out, line, (size_t)n - 1);
    out[n - 1] = '\n';
    out[n] = '\0';
    return n;
}

static const mcp_transport_vtbl STDIO_VTBL = {
    .open = stdio_open,
    .close = stdio_close,
    .send = stdio_send,
    .recv_line = stdio_recv_line,
};

const mcp_transport_vtbl *mcp_stdio_get_transport_vtbl(void)
{
    return &STDIO_VTBL;
}

void mcp_stdio_bind_fds(mcp_transport *t, int in_fd, int out_fd,
                        int owns_in, int owns_out)
{
    if (!t || !t->impl || t->vtbl != &STDIO_VTBL) return;
    stdio_transport *s = t->impl;
    if (s->rx_buf) return;
    s->in_fd = in_fd;
    s->out_fd = out_fd;
    s->owns_in = owns_in;
    s->owns_out = owns_out;
}

static mcp_transport *alloc_stdio_transport(size_t receive_limit)
{
    stdio_transport *s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->base.vtbl = &STDIO_VTBL;
    s->base.impl = s;
    s->rx_cap = receive_limit + 1;
    s->in_fd = s->out_fd = -1;
    s->in_flags = s->out_flags = -1;
    return &s->base;
}

mcp_transport *mcp_stdio_create_client_transport(void)
{
    return alloc_stdio_transport(MCP_MAX_RESPONSE_BYTES);
}

mcp_transport *mcp_stdio_create_server_transport(void)
{
    return alloc_stdio_transport(MCP_MAX_MESSAGE_BYTES);
}
