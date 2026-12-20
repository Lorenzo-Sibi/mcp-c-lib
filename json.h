#ifndef MCP_JSON_H
#define MCP_JSON_H

#include <stddef.h>

#ifndef JSMN_H
#define JSMN_HEADER
#include "third_party/jsmn/jsmn.h"
#undef JSMN_HEADER
#else
#include "third_party/jsmn/jsmn.h"
#endif

typedef struct {
    const char *ptr;
    size_t len;
} mcp_json_slice;

int mcp_json_parse(const char *json, jsmntok_t *tokens, unsigned int token_cap);
int mcp_json_get_member(const char *json, const jsmntok_t *tokens, int object_index, const char *key);
int mcp_json_match_token(const char *json, jsmntok_t token, const char *value);
mcp_json_slice mcp_json_get_slice(const char *json, jsmntok_t token);
int mcp_json_escape_string(char *out, size_t cap, const char *input);

#endif
