// Author: Lorenzo Sibi

#include "transport.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "status.h"

#define ERR_MSG_BUFF_SIZE 128

static void transport_perror(mcp_transport *t, const char *err_msg)
{
    char msg[ERR_MSG_BUFF_SIZE];
    unsigned int owner = t ? t->owner : 0;
    const char *err = err_msg ? err_msg : "error";
    snprintf(msg, sizeof(msg), "[%c] %s", owner, err);
    perror(msg);
}

static int set_nonblock(int fd, int on)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) return -1;
    if (on) flags |= O_NONBLOCK;
    else flags &= ~O_NONBLOCK;
    return fcntl(fd, F_SETFL, flags);
}

static int wait_fd(int fd, short events, int timeout_ms)
{
    struct pollfd pfd;
    pfd.fd = fd;
    pfd.events = events;
    pfd.revents = 0;

    for (;;) {
        int r = poll(&pfd, 1, timeout_ms);
        if (r < 0 && errno == EINTR) continue;
        return r;
    }
}

static int ensure_rx_cap(mcp_transport *t, size_t need)
{
    if (t->rx_cap >= need) return 0;

    size_t newcap = (t->rx_cap == 0) ? 4096 : t->rx_cap;
    while (newcap < need) newcap *= 2;

    char *p = (char *)realloc(t->rx_buf, newcap);
    if (!p) return -1;

    t->rx_buf = p;
    t->rx_cap = newcap;
    return 0;
}

static int fill_rx(mcp_transport *t, int timeout_ms)
{
    int pr = wait_fd(t->in_fd, POLLIN, timeout_ms);
    if (pr == 0) return MCP_TIMEOUT;
    if (pr < 0) return MCP_ERROR;

    if (ensure_rx_cap(t, t->rx_len + 4096) < 0) return MCP_ERROR;

    ssize_t r = read(t->in_fd, t->rx_buf + t->rx_len, t->rx_cap - t->rx_len);
    if (r == 0) return MCP_EOF;
    if (r < 0) {
        if (errno == EINTR) return fill_rx(t, timeout_ms);
        if (errno == EAGAIN || errno == EWOULDBLOCK) return MCP_EOF;
        return MCP_ERROR;
    }

    t->rx_len += (size_t)r;
    return (int)r;
}

static int stdio_open(mcp_transport *t, const char *endpoint)
{
    (void)endpoint;
    if (!t) return MCP_ERROR;

    t->mechanism = MCP_TRANSPORT_STDIO;

    if (t->in_fd < 0) t->in_fd = STDIN_FILENO;
    if (t->out_fd < 0) t->out_fd = STDOUT_FILENO;
    t->owns_in = t->owns_out = 1;

    if (set_nonblock(t->in_fd, 1) < 0) return MCP_ERROR;
    if (set_nonblock(t->out_fd, 1) < 0) return MCP_ERROR;

    t->rx_len = 0;
    if (t->rx_cap == 0 && ensure_rx_cap(t, 4096) < 0) return MCP_ERROR;

    return 0;
}

static int stdio_close(mcp_transport *t)
{
    if (!t) return MCP_ERROR;

    if (t->owns_in && t->in_fd >= 0) close(t->in_fd);
    if (t->owns_out && t->out_fd >= 0 && t->out_fd != t->in_fd) {
        close(t->out_fd);
    }

    t->in_fd = -1;
    t->out_fd = -1;
    free(t->rx_buf);
    t->rx_buf = NULL;
    t->rx_len = 0;
    t->rx_cap = 0;
    return 0;
}

static int stdio_send(mcp_transport *t, const char *data, size_t len, int timeout_ms)
{
    if (!t || !data) return MCP_ERROR;

    size_t off = 0;
    while (off < len) {
        int pr = wait_fd(t->out_fd, POLLOUT, timeout_ms);
        if (pr == 0) return MCP_TIMEOUT;
        if (pr < 0) return MCP_ERROR;

        ssize_t w = write(t->out_fd, data + off, len - off);
        if (w < 0) {
            if (errno == EINTR) continue;
            if (errno == EAGAIN || errno == EWOULDBLOCK) continue;
            transport_perror(t, "write");
            return MCP_ERROR;
        }
        off += (size_t)w;
    }

    return (int)off;
}

static int stdio_recv_line(mcp_transport *t, char *out, size_t cap, int timeout_ms)
{
    if (!t || !out || cap == 0) return MCP_ERROR;

    for (;;) {
        for (size_t i = 0; i < t->rx_len; i++) {
            if (t->rx_buf[i] == '\n') {
                size_t n = i + 1;
                size_t copy = (n < cap - 1) ? n : (cap - 1);

                memcpy(out, t->rx_buf, copy);
                out[copy] = '\0';

                size_t remain = t->rx_len - n;
                memmove(t->rx_buf, t->rx_buf + n, remain);
                t->rx_len = remain;

                return (int)copy;
            }
        }

        int fr = fill_rx(t, timeout_ms);
        if (fr == MCP_TIMEOUT) return MCP_TIMEOUT;
        if (fr == MCP_EOF) {
            if (t->rx_len == 0) return MCP_EOF;

            size_t copy = (t->rx_len < cap - 1) ? t->rx_len : (cap - 1);
            memcpy(out, t->rx_buf, copy);
            out[copy] = '\0';
            t->rx_len = 0;
            return (int)copy;
        }
        if (fr < 0) return MCP_ERROR;
    }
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

void mcp_stdio_bind_fds(mcp_transport *t,
                                  int in_fd,
                                  int out_fd,
                                  int owns_in,
                                  int owns_out)
{
    if (!t) return;
    t->in_fd = in_fd;
    t->out_fd = out_fd;
    t->owns_in = owns_in ? 1U : 0U;
    t->owns_out = owns_out ? 1U : 0U;
}

static mcp_transport *alloc_stdio_transport(void)
{
    mcp_transport *t = (mcp_transport *)malloc(sizeof(mcp_transport));
    if (!t) {
        perror("malloc: stdio transport");
        return NULL;
    }

    t->vtbl = mcp_stdio_get_transport_vtbl();
    t->mechanism = "not-open";
    t->owner = 'U';
    t->in_fd = -1;
    t->out_fd = -1;
    t->owns_in = 0;
    t->owns_out = 0;
    t->rx_buf = NULL;
    t->rx_len = 0;
    t->rx_cap = 0;
    t->impl = NULL;
    return t;
}

mcp_transport *mcp_stdio_create_client_transport(void)
{
    mcp_transport *t = alloc_stdio_transport();
    if (t) t->owner = 'C';
    return t;
}

mcp_transport *mcp_stdio_create_server_transport(void)
{
    mcp_transport *t = alloc_stdio_transport();
    if (t) t->owner = 'S';
    return t;
}
