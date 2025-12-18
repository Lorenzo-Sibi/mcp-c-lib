#pragma once

// Author: Lorenzo Sibi

#include <stddef.h>
#include <wait.h>

#include "transport.h"
#include "status.h"


typedef struct {
    mcp_transport* transport;
    int next_msg_id;
} mcp_Client;

typedef struct {
    mcp_transport* transport;
    int next_msg_id;
    // Add server-specific fields here
} mcp_Server;

/* Client APIs */
mcp_Client* mcp_client_create(char* transport_str);
int mcp_client_send(mcp_Client* c, const char* method, const char* params_json);
int mcp_client_recv(mcp_Client* c, char* out, size_t cap, int timeout_ms);
void mcp_client_destroy(mcp_Client* c);

/* Server APIs */
mcp_Server* mcp_server_create(char* transport_str);
int mcp_server_recv(mcp_Server* s, char* out, size_t cap, int timeout_ms);
int mcp_server_send(mcp_Server* s, const char* method, const char* params_json);
void mcp_server_destroy(mcp_Server* s);
void mcp_server_run(mcp_Server* server);

stdio_child mcp_spawn_server(const char *server_exe); // sdtio helper function for launching server as subprocess