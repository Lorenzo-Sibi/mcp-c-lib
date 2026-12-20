#pragma once

// Author: Lorenzo Sibi

#include <stddef.h>

#include "json.h"

#define MCP_RPC_REQUEST_MESSAGE         0x01
#define MCP_RPC_RESPONSE_MESSAGE        0x02
#define MCP_RPC_RESULT_MESSAGE          0x03
#define MCP_RPC_ERROR_MESSAGE           0x04
#define MCP_RPC_NOTIFICATION_MESSAGE    0x05
#define MCP_RPC_BATCH_REQUEST_MESSAGE   0x06
#define MCP_RPC_BATCH_RESPONSE_MESSAGE  0x07

#define MCP_METHOD_INITIALIZE  "initialize"
#define MCP_METHOD_INITIALIZED "notifications/initialized"
#define MCP_METHOD_PING        "ping"
#define MCP_METHOD_ECHO        "echo"
#define MCP_METHOD_TOOLS_LIST  "tools/list"
#define MCP_METHOD_TOOLS_CALL  "tools/call"
#define MCP_METHOD_CANCELLED   "notifications/cancelled"

#define MCP_RPC_MAX_TIMEOUT_MS 5000
#define MCP_RPC_DEFAULT_TIMEOUT_MS 2000
#define MCP_RPC_RESET_TIMEOUT_ON_PROGRESS 1

typedef enum {
    MCP_RPC_KIND_INVALID = 0,
    MCP_RPC_KIND_REQUEST,
    MCP_RPC_KIND_NOTIFICATION
} mcp_rpc_kind;

typedef enum {
    MCP_RPC_ID_NONE = 0,
    MCP_RPC_ID_NUMBER,
    MCP_RPC_ID_STRING
} mcp_rpc_id_type;

typedef struct {
    mcp_rpc_id_type type;
    long number;
    mcp_json_slice string;
} mcp_rpc_id;

typedef struct {
    long id;
    int has_id;
    mcp_rpc_id rpc_id;
    mcp_json_slice method;
    mcp_json_slice params_json;
} mcp_request;

typedef struct {
    mcp_json_slice method;
    mcp_json_slice params_json;
} mcp_notification;

typedef struct {
    long id;
    const char *result_json;
} mcp_result_response;

typedef struct {
    long id;
    int has_id;
    int code;
    const char *message;
    const char *data_json;
} mcp_error_response;

typedef struct {
    mcp_rpc_kind kind;
    mcp_request request;
    mcp_notification notification;
} mcp_rpc_message;

int mcp_rpc_decode(const char *json, mcp_rpc_message *out);
int mcp_rpc_recover_id(const char *json, mcp_rpc_id *out);
int mcp_rpc_write_result_with_id(char *out, size_t cap, const mcp_rpc_id *id, const char *result_json);
int mcp_rpc_write_result(char *out, size_t cap, long id, const char *result_json);
int mcp_rpc_write_error_with_id(char *out, size_t cap, const mcp_rpc_id *id, int code, const char *message, const char *data_json);
int mcp_rpc_write_error(char *out, size_t cap, int has_id, long id, int code, const char *message, const char *data_json);
