#ifndef MCP_JSON_INTERNAL_H
#define MCP_JSON_INTERNAL_H

#include "json.h"
#include "mcp_config.h"

/* A negative length indicates that the input exceeds its byte budget. */
int mcp_json_measure(const char *json, size_t limit);
int mcp_json_parse_bounded(const char *json, int length, jsmntok_t *tokens, unsigned int token_cap, int parent_depth);

#endif
