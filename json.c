#define JSMN_STATIC
#include "third_party/jsmn/jsmn.h"

#include "json.h"

#include <string.h>

static int token_span_valid(jsmntok_t token)
{
    return token.start >= 0 && token.end >= token.start;
}

static int token_total_count(const jsmntok_t *tokens, int index)
{
    int total = 1;

    if (tokens[index].type == JSMN_OBJECT) {
        int child = index + 1;
        for (int i = 0; i < tokens[index].size; i++) {
            total += token_total_count(tokens, child);
            child = index + total;
            total += token_total_count(tokens, child);
            child = index + total;
        }
    } else if (tokens[index].type == JSMN_ARRAY) {
        int child = index + 1;
        for (int i = 0; i < tokens[index].size; i++) {
            int nested = token_total_count(tokens, child);
            total += nested;
            child += nested;
        }
    }

    return total;
}

int mcp_json_parse(const char *json, jsmntok_t *tokens, unsigned int token_cap) {
    if (!json || !tokens || token_cap == 0) return -1;

    jsmn_parser parser;
    jsmn_init(&parser);
    return jsmn_parse(&parser, json, strlen(json), tokens, token_cap);
}

int mcp_json_get_member(const char *json, const jsmntok_t *tokens, int object_index, const char *key) {
    if (!json || !tokens || !key || object_index < 0) return -1;
    if (tokens[object_index].type != JSMN_OBJECT) return -1;

    int child = object_index + 1;
    for (int i = 0; i < tokens[object_index].size; i++) {
        int key_index = child;
        int value_index = key_index + 1;

        if (tokens[key_index].type == JSMN_STRING &&
            mcp_json_match_token(json, tokens[key_index], key)) {
            return value_index;
        }

        child = value_index + token_total_count(tokens, value_index);
    }

    return -1;
}

int mcp_json_match_token(const char *json, jsmntok_t token, const char *value) {
    if (!json || !value || !token_span_valid(token)) return 0;

    size_t token_len = (size_t)(token.end - token.start);
    size_t value_len = strlen(value);
    return token_len == value_len && strncmp(json + token.start, value, value_len) == 0;
}

mcp_json_slice mcp_json_get_slice(const char *json, jsmntok_t token) {
    mcp_json_slice slice;
    slice.ptr = NULL;
    slice.len = 0;

    if (!json || !token_span_valid(token)) return slice;

    slice.ptr = json + token.start;
    slice.len = (size_t)(token.end - token.start);
    return slice;
}

int mcp_json_escape_string(char *out, size_t cap, const char *input) {
    if (!out || cap == 0 || !input) return -1;

    size_t used = 0;
    for (const char *p = input; *p; p++) {
        const char *escape = NULL;
        char escaped[3] = {0};

        switch (*p) {
        case '"':
            escape = "\\\"";
            break;
        case '\\':
            escape = "\\\\";
            break;
        case '\n':
            escape = "\\n";
            break;
        case '\r':
            escape = "\\r";
            break;
        case '\t':
            escape = "\\t";
            break;
        default:
            escaped[0] = *p;
            escape = escaped;
            break;
        }

        size_t escape_len = strlen(escape);
        if (used + escape_len >= cap) {
            out[0] = '\0';
            return -1;
        }

        memcpy(out + used, escape, escape_len);
        used += escape_len;
    }

    out[used] = '\0';
    return (int)used;
}
