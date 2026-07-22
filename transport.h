// Author: Lorenzo Sibi

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <stddef.h>
#include <fcntl.h>
#include <errno.h>
#include <poll.h>
#include <sys/types.h>

#include "status.h"

#define STDIO_TRANS    "stdio"
#define HTTP_TRANS     "http"

#define ERR_MSG_BUFF_SIZE 128

typedef struct mcp_transport_vtbl mcp_transport_vtbl;

typedef struct {
  const mcp_transport_vtbl* vtbl;
  const char* mechanism;  // "stdio", "tcp"
  unsigned char owner;

  int in_fd;     		// file descriptor for reading
  int out_fd;        		// file descriptor for writing
  unsigned owns_in  : 1;  	// if set, close in_fd on transport close
  unsigned owns_out : 1;  	// if set, close out_fd on transport close

  char*  rx_buf;
  size_t rx_len;
  size_t rx_cap;

  void* impl;             	// transport-specific data (e.g. TCP socket)
} mcp_transport;


// C doesn't provide automatic dynamic dispatch, so here it is an implementation of virtual function table (vtable)
// as an alternative to provide an uniform interface for interacting with the MCP's transports. The idea is to define
// a struct full of function pointers representing the interface for a transport. Each concrete transport 
// (stdio, streamable-http, ...) defines a static mcp_transport_vtbl with its own functions.

typedef struct mcp_transport_vtbl{
  int  (*open)(mcp_transport*, const char* endpoint);  /* "stdio", "tcp://host:port" */
  int  (*close)(mcp_transport*);
  /* Blocking send/recv of a single complete JSON message (newline-delimited). */
  int  (*send)(mcp_transport*, const char* data, size_t len, int timeout_ms);
  int  (*recv_line)(mcp_transport*, char* out, size_t cap, int timeout_ms);
} mcp_transport_vtbl;

typedef struct {
  int to_child_w; 
  int from_chlid_r;
  pid_t pid;
} stdio_child;

static inline const mcp_transport_vtbl* mcp_transport_stdio_vtbl(void);
const mcp_transport_vtbl* mcp_transport_http_vtbl(void); // TODO (REQUIRED)
const mcp_transport_vtbl* mcp_transport_tcp_vtbl(void); /* optional */
static inline void _perror(mcp_transport* t, const char *err_msg) {
    char msg[ERR_MSG_BUFF_SIZE];
    unsigned int owner = t ? t->owner : 0;
    const char *err = err_msg ? err_msg : "error";
    snprintf(msg, sizeof(msg), "[%c] %s", owner, err);
    perror(msg);
}

static int set_nonblock(int fd, int on) {
  int flags = fcntl(fd, F_GETFL, 0);
  if (flags < 0) return -1;
  if (on) flags |= O_NONBLOCK;
  else    flags &= ~O_NONBLOCK;
  return fcntl(fd, F_SETFL, flags);
}

static int wait_fd(int fd, short events, int timeout_ms) {
  struct pollfd pfd;
  pfd.fd = fd;
  pfd.events = events;
  pfd.revents = 0;

  for (;;) {
    int r = poll(&pfd, 1, timeout_ms);
    if (r < 0 && errno == EINTR) continue;
    return r; // 0 timeout, 1 ready, <0 error
  }
}

static int ensure_rx_cap(mcp_transport* t, size_t need) {
  if (t->rx_cap >= need) return 0;
  size_t newcap = (t->rx_cap == 0) ? 4096 : t->rx_cap;
  while (newcap < need) newcap *= 2;

  char* p = (char*)realloc(t->rx_buf, newcap);
  if (!p) return -1;
  t->rx_buf = p;
  t->rx_cap = newcap;
  return 0;
}

// Pull bytes from fd into internal buffer.
static int fill_rx(mcp_transport* t, int timeout_ms) {
  int pr = wait_fd(t->in_fd, POLLIN, timeout_ms);
  if (pr == 0) return MCP_TIMEOUT;   // timeout
  if (pr < 0)  return MCP_ERROR;  // poll error

  // Ensure room for a chunk read
  if (ensure_rx_cap(t, t->rx_len + 4096) < 0) return MCP_ERROR;

  ssize_t r = read(t->in_fd, t->rx_buf + t->rx_len, t->rx_cap - t->rx_len);
  if (r == 0) return MCP_EOF; // EOF
  if (r < 0) {
    if (errno == EINTR) return fill_rx(t, timeout_ms);
    if (errno == EAGAIN || errno == EWOULDBLOCK) return MCP_EOF;
    return MCP_ERROR;
  }
  t->rx_len += (size_t)r;
  return (int)r;
}

/*  stdio-specific APIs */

static int stdio_open(mcp_transport* t, const char* endpoint) {
  (void)endpoint;
  t->mechanism = STDIO_TRANS;

  if (t->in_fd < 0) t->in_fd = STDIN_FILENO;
  if (t->out_fd < 0) t->out_fd = STDOUT_FILENO;
  t->owns_in = t->owns_out = 1;

  if (set_nonblock(t->in_fd, 1)  < 0) return -1;
  if (set_nonblock(t->out_fd, 1) < 0) return -1;

  t->rx_len = 0;
  if (t->rx_cap == 0 && ensure_rx_cap(t, 4096) < 0) return -1;

  return 0;
}

static int stdio_close(mcp_transport* t) {
  if (!t) return -1;

  if (t->owns_in && t->in_fd >= 0) close(t->in_fd);
  if (t->owns_out && t->out_fd >= 0 && t->out_fd != t->in_fd) {
    close(t->out_fd);
  }
  free(t->rx_buf);
  t->rx_buf = NULL;
  t->rx_len = t->rx_cap = 0;
  return 0;
}

static int stdio_send(mcp_transport* t, const char* data, size_t len, int timeout_ms) { 
  if (!t || !data) return -1;
  size_t off = 0;

  while (off < len) {
    int pr = wait_fd(t->out_fd, POLLOUT, timeout_ms);
    if (pr == 0) return MCP_TIMEOUT;      // timeout: wrote nothing more
    if (pr < 0)  return MCP_ERROR;     // poll error

    ssize_t w = write(t->out_fd, data + off, len - off);
    if (w < 0) {
      if (errno == EINTR) continue;
      if (errno == EAGAIN || errno == EWOULDBLOCK) continue;
      _perror(t, "write");
      return -1;
    }
    off += (size_t)w;
  }

  return (int)off;
}

static int stdio_recv_line(mcp_transport* t, char* out, size_t cap, int timeout_ms) {
  /*
    Returns:
      On syccess the number of bytes read is returned or MCP_EOF (= 0) if EOF.
      On error a negative number is returned:
        - MCP_ERROR   = -1 
        - MPC_TIMEOUT = -2

  */
  if (!t || !out || cap == 0) return MCP_ERROR;

  for (;;) {
    // Do we already have a newline in the buffer?
    for (size_t i = 0; i < t->rx_len; i++) {
      if (t->rx_buf[i] == '\n') {
        size_t n = i + 1;               // include '\n'
        size_t copy = (n < cap - 1) ? n : (cap - 1);

        memcpy(out, t->rx_buf, copy);
        out[copy] = '\0';

        // Consume from internal buffer
        size_t remain = t->rx_len - n;
        memmove(t->rx_buf, t->rx_buf + n, remain);
        t->rx_len = remain;

        return (int)copy;
      }
    }

    // Need more data
    int fr = fill_rx(t, timeout_ms);
    if (fr == MCP_TIMEOUT)  return MCP_TIMEOUT;   // timeout
    if (fr == MCP_EOF) {
      // EOF: return whatever we have (or 0 if empty)
      if (t->rx_len == 0) return MCP_EOF;
      size_t copy = (t->rx_len < cap - 1) ? t->rx_len : (cap - 1);
      memcpy(out, t->rx_buf, copy);
      out[copy] = '\0';
      t->rx_len = 0;
      return (int)copy;
    }
    if (fr < 0) return MCP_ERROR;    // error
  }
};

static const mcp_transport_vtbl STDIO_VTBL = {
  .open=stdio_open, .close=stdio_close, .send=stdio_send, .recv_line=stdio_recv_line
};

const mcp_transport_vtbl* mcp_transport_stdio_vtbl(void){ return &STDIO_VTBL; }

static inline void mcp_transport_stdio_bind_fds(mcp_transport* t,
                                  int in_fd, int out_fd,
                                  int owns_in, int owns_out) {
  if (!t) return;
  t->in_fd = in_fd;
  t->out_fd = out_fd;
  t->owns_in = owns_in;
  t->owns_out = owns_out;
}

static inline mcp_transport* alloc_stdio_transport() {
  mcp_transport* t = (mcp_transport*)malloc(sizeof(mcp_transport));
  if(!t) {
    perror("malloc: stdio client transport");
    return NULL;
  }
  t->vtbl = mcp_transport_stdio_vtbl();
  t->mechanism = "not-open";
  t->in_fd = -1;
  t->out_fd = -1;
  t->owns_in = 0;
  t->owns_out = 0;
  t->impl = NULL;
  t->owner = 'U';
  return t;
}

/* 
  Requirements:

  1. The client launches the MCP server as a subprocess. (TODO)
  2. Messages are individual JSON-RPC requests, notifications, or responses. (TODO)
  3. The client reads JSON-RPC messages from its standard output (stdout) and sends messages to its standard input (stdin).
  4. The client MUST NOT write anything to the server’s stdin that is not a valid MCP message.
*/
static inline mcp_transport* create_client_transport_stdio() {
  mcp_transport* t = alloc_stdio_transport();
  t->owner = 'C';
  return t;
}

/*
  Requirements:
  1. The server reads JSON-RPC messages from its standard input (stdin) and sends messages to its standard output (stdout).
  2. Messages are individual JSON-RPC requests, notifications, or responses.
  3. Messages are delimited by newlines, and MUST NOT contain embedded newlines.
  4. The server MAY write UTF-8 strings to its standard error (stderr) for any logging purposes including informational, debug, and error messages.
  5. The server MUST NOT write anything to its stdout that is not a valid MCP message.

*/
static inline mcp_transport* create_server_transport_stdio() {
  mcp_transport* t = alloc_stdio_transport();
  t->owner = 'S';
  return t;
}


mcp_transport* create_client_transport_http();
mcp_transport* create_server_transport_http();
