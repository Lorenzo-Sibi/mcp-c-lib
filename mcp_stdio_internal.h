#ifndef MCP_STDIO_INTERNAL_H
#define MCP_STDIO_INTERNAL_H

#include "mcp_stdio.h"

/* Borrow a terminated line until the next receive. The return count includes
 * the LF that was replaced with NUL, so a blank line differs from EOF. */
int mcp_stdio_read_frame(mcp_transport *transport, const char **line, int timeout_ms);

#endif
