#include "mcp.h"


/* Client base APIs Implementation */


mcp_client* mcp_client_create(char* transport_str) {
    mcp_client* c = (mcp_client*)malloc(sizeof(mcp_client));
    mcp_transport *transport = { 0 };
    if (strncmp(transport_str, STDIO_TRANS, 5) == 0) {
        transport = create_client_transport_stdio();
    } else if (strncmp(transport_str, HTTP_TRANS, 4) == 0) {
        // transport = create_client_transport_http();
    }
    c->transport = transport;
    c->next_msg_id = 1;
    return c;
}

void mcp_client_destroy(mcp_client* c) {
    if(!c) return;
    c->transport->vtbl->close(c->transport);
    free(c->transport);
    free(c);
}


int mcp_client_send(mcp_client* c, const char* method, const char* params_json) {
    if(!c || !method) return -1; // TODO: error handling
    char buffer[1024];
    char* content;
    if (!params_json) content = "{\"jsonrpc\":\"2.0\",\"id\":%d,\"method\":\"%s\"}\n";
    else content = "{\"jsonrpc\":\"2.0\",\"id\":%d,\"method\":\"%s\",\"params\":%s}\n";
    
    int n = snprintf(buffer, sizeof(buffer), content, c->next_msg_id++, method, params_json);
    
    if(n > 0 && (size_t)n < sizeof(buffer)) {
        int result = c->transport->vtbl->send(c->transport, buffer, (size_t)n, 5000);
        fprintf(stderr, "[C] Sending(%d bytes): %s", result, buffer);
        return result;
    }
    return -1;
}


int mcp_client_recv(mcp_client *c, char *out, size_t cap, int timeout_ms) {
    if(!c || !out || cap == 0) return MCP_ERROR; // TODO: error handling
    int result = c->transport->vtbl->recv_line(c->transport, out, cap, timeout_ms);
    if(result == MCP_ERROR) {
        perror("client recv");
        return result;
    }
    fprintf(stderr, "[C] Received (%d bytes): %s", result, out);
    if(result == 0) fprintf(stderr, "\n");
    return result;
}


int main() {
    return 0;
}