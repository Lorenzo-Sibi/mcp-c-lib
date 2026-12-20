#ifndef MCP_CONFIG_H
#define MCP_CONFIG_H

#include <limits.h>

#define MCP_LIBRARY_VERSION "0.0.3"

/* All translation units, including the application, must use the same limits.
 * Message and response limits count JSON bytes, excluding LF and NUL. */
#ifndef MCP_EMBEDDED
#define MCP_EMBEDDED 0
#endif
#ifndef MCP_MAX_MESSAGE_BYTES
#define MCP_MAX_MESSAGE_BYTES (MCP_EMBEDDED ? 2048 : 8192)
#endif
#ifndef MCP_MAX_RESPONSE_BYTES
#define MCP_MAX_RESPONSE_BYTES (MCP_EMBEDDED ? 2048 : 8192)
#endif
#ifndef MCP_MAX_TOOLS
#define MCP_MAX_TOOLS (MCP_EMBEDDED ? 4 : 16)
#endif
#ifndef MCP_RPC_TOKEN_CAP
#define MCP_RPC_TOKEN_CAP (MCP_EMBEDDED ? 64 : 128)
#endif
#ifndef MCP_JSON_MAX_DEPTH
#define MCP_JSON_MAX_DEPTH 16
#endif
#ifndef MCP_STDIO_SEND_CAP
#define MCP_STDIO_SEND_CAP 1024
#endif
#define MCP_DEFAULT_TIMEOUT_MS 5000

#if MCP_MAX_MESSAGE_BYTES < 1 || MCP_MAX_MESSAGE_BYTES > INT_MAX - 2 || MCP_MAX_RESPONSE_BYTES < 1 || MCP_MAX_RESPONSE_BYTES > INT_MAX - 2
#error "JSON byte limits must be positive and leave room for LF and NUL"
#endif
#if MCP_MAX_TOOLS < 1 || MCP_RPC_TOKEN_CAP < 1 || MCP_JSON_MAX_DEPTH < 1 || MCP_STDIO_SEND_CAP < 3
#error "Invalid tool, parser or stdio capacity"
#endif

#endif
