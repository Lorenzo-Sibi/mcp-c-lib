// Author: Lorenzo Sibi

#ifndef MCP_STATUS_H
#define MCP_STATUS_H

#include "mcp_config.h"

#define MCP_EOF 0
#define MCP_ERROR -1
#define MCP_TIMEOUT -2
#define MCP_FRAME_REJECTED -3

#define MCP_RPC_PARSE_ERROR      -32700
#define MCP_RPC_INVALID_REQUEST  -32600
#define MCP_RPC_METHOD_NOT_FOUND -32601
#define MCP_RPC_INVALID_PARAMS   -32602
#define MCP_RPC_INTERNAL_ERROR   -32603
#define MCP_RPC_UNSUPPORTED_PROTOCOL_VERSION -32022

/*
typedef enum {
  MCP_OK = 0,
  MCP_ERR_INVALID = 1,
  MCP_ERR_IO = 2,
  MCP_ERR_JSON = 3,
  MCP_ERR_TIMEOUT = 4,
  MCP_ERR_NOT_FOUND = 5,
  MCP_ERR_TOOL = 6,
  MCP_ERR_CANCELED = 7,
  MCP_ERR_INTERNAL = 255
} mcp_status_t;

const char* mcp_status_str(mcp_status_t s);
int mcp_status_to_rpc(mcp_status_t s); negative JSON-RPC code 
*/

#endif
