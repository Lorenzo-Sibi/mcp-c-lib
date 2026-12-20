#define JSMN_STATIC
#include "third_party/jsmn/jsmn.h"

#include "json_internal.h"

#include <string.h>

static int token_span_valid(jsmntok_t token)
{
    return token.start >= 0 && token.end >= token.start;
}

/* jsmn counts object keys as children and values as children of the keys.
 * Walk the flat token array without recursing on nested client capabilities. */
static int next_token(const jsmntok_t *tokens, int index)
{
    int end = index + 1;
    while (index < end) end += tokens[index++].size;
    return end;
}

int mcp_json_measure(const char *json, size_t limit)
{
    if (!json) return -1;
    for (size_t i = 0; i <= limit; i++) {
        if (json[i] == '\0') return (int)i;
    }
    return -1;
}

static int skip_space(const char *json, int pos, int len)
{
    while (pos < len && (json[pos] == ' ' || json[pos] == '\t' ||
                         json[pos] == '\r' || json[pos] == '\n')) pos++;
    return pos;
}

static int is_digit(char c)
{
    return c >= '0' && c <= '9';
}

/* jsmn tokenizes primitives without checking the literal or number grammar. */
static int valid_primitive(const char *p, const char *end)
{
    if (p == end) return 0;
    if (end - p == 4 && (!memcmp(p, "true", 4) || !memcmp(p, "null", 4))) return 1;
    if (end - p == 5 && !memcmp(p, "false", 5)) return 1;
    if (*p == '-') p++;
    if (p == end || !is_digit(*p)) return 0;
    if (*p++ != '0') while (p < end && is_digit(*p)) p++;
    if (p < end && *p == '.') {
        p++;
        if (p == end || !is_digit(*p)) return 0;
        while (p < end && is_digit(*p)) p++;
    }
    if (p < end && (*p == 'e' || *p == 'E')) {
        p++;
        if (p < end && (*p == '+' || *p == '-')) p++;
        if (p == end || !is_digit(*p)) return 0;
        while (p < end && is_digit(*p)) p++;
    }
    return p == end;
}

/* Escape syntax is checked by jsmn. Check the unescaped bytes here. */
static int valid_string(const char *p, const char *end)
{
    while (p < end) {
        unsigned char c = (unsigned char)*p++;
        if (c < 0x20) return 0;
        if (c < 0x80) continue;
        if (c < 0xc2 || c > 0xf4) return 0;
        int n = c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3;
        if (end - p < n) return 0;
        unsigned char first = (unsigned char)*p;
        if ((c == 0xe0 && first < 0xa0) || (c == 0xed && first >= 0xa0) ||
            (c == 0xf0 && first < 0x90) || (c == 0xf4 && first >= 0x90)) return 0;
        while (n--) if (((unsigned char)*p++ & 0xc0) != 0x80) return 0;
    }
    return 1;
}

/* Walk the flat token list once. Verify the punctuation between tokens,
 * closing each container at its recorded end, without recursive calls. */
int mcp_json_parse_bounded(const char *json, int length, jsmntok_t *tokens,
                           unsigned int token_cap, int parent_depth)
{
    if (!json || !tokens || length < 1 || !token_cap) return JSMN_ERROR_INVAL;
    jsmn_parser parser;
    jsmn_init(&parser);
    int count = jsmn_parse(&parser, json, (size_t)length, tokens, token_cap);
    if (count < 0) return count;
    if (!count) return JSMN_ERROR_INVAL;

    int parents[MCP_JSON_MAX_DEPTH];
    int depth = 0, pos = 0, need_value = 0;
    for (int i = 0; i < count; i++) {
        const jsmntok_t *token = &tokens[i];
        if (depth == 0) {
            if (i != 0) return JSMN_ERROR_INVAL;
        } else {
            const jsmntok_t *parent = &tokens[parents[depth - 1]];
            if (need_value) {
                pos = skip_space(json, pos, length);
                if (pos == length || json[pos++] != ':') return JSMN_ERROR_INVAL;
                need_value = 0;
            } else {
                if (pos != parent->start + 1) {
                    pos = skip_space(json, pos, length);
                    if (pos == length || json[pos++] != ',') return JSMN_ERROR_INVAL;
                }
                if (parent->type == JSMN_OBJECT) {
                    if (token->type != JSMN_STRING || token->size != 1) return JSMN_ERROR_INVAL;
                    need_value = 1;
                }
            }
        }
        pos = skip_space(json, pos, length);
        if (pos == length || pos + (token->type == JSMN_STRING) != token->start) return JSMN_ERROR_INVAL;
        if (token->type == JSMN_OBJECT || token->type == JSMN_ARRAY) {
            if (depth + parent_depth >= MCP_JSON_MAX_DEPTH) return JSMN_ERROR_NOMEM;
            parents[depth++] = i;
            pos++;
        } else {
            if (!need_value && token->size != 0) return JSMN_ERROR_INVAL;
            const char *start = json + token->start;
            const char *end = json + token->end;
            if (token->type == JSMN_STRING) {
                if (!valid_string(start, end)) return JSMN_ERROR_INVAL;
                pos = token->end + 1;
            } else {
                if (!valid_primitive(start, end)) return JSMN_ERROR_INVAL;
                pos = token->end;
            }
        }
        while (depth && !need_value) {
            int end = tokens[parents[depth - 1]].end;
            if (skip_space(json, pos, length) != end - 1) break;
            pos = end;
            depth--;
        }
    }
    return depth || skip_space(json, pos, length) != length ? JSMN_ERROR_INVAL : count;
}

int mcp_json_parse(const char *json, jsmntok_t *tokens, unsigned int token_cap)
{
    int len = mcp_json_measure(json, MCP_MAX_MESSAGE_BYTES);
    return mcp_json_parse_bounded(json, len, tokens, token_cap, 0);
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

        child = next_token(tokens, value_index);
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
        unsigned char c = (unsigned char)*p;
        if (c >= 0x20 && c != '"' && c != '\\') {
            if (cap - used <= 1) goto full;
            out[used++] = *p;
            continue;
        }
        if (cap - used <= 2) goto full;
        out[used++] = '\\';
        switch (c) {
        case '"': case '\\': out[used++] = *p; break;
        case '\n': out[used++] = 'n'; break;
        case '\r': out[used++] = 'r'; break;
        case '\t': out[used++] = 't'; break;
        default: {
            static const char hex[] = "0123456789abcdef";
            if (cap - used <= 5) goto full;
            out[used++] = 'u';
            out[used++] = '0';
            out[used++] = '0';
            out[used++] = hex[c >> 4];
            out[used++] = hex[c & 15];
        }
        }
    }
    out[used] = '\0';
    return (int)used;

full:
    out[0] = '\0';
    return -1;
}
