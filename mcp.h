#pragma once

// Author: Lorenzo Sibi

#include <stddef.h>
#include <wait.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "transport.h"
#include "status.h"


typedef struct {
    mcp_transport* transport;
    int next_msg_id;
} mcp_client;

typedef struct {
    mcp_transport* transport;
    int next_msg_id;
    // Add server-specific fields here
} mcp_server;

/* Client APIs */
mcp_client* mcp_client_create(char* transport_str);
int mcp_client_send(mcp_client* c, const char* method, const char* params_json);
int mcp_client_recv(mcp_client* c, char* out, size_t cap, int timeout_ms);
void mcp_client_destroy(mcp_client* c);

/* Server APIs */
mcp_server* mcp_server_create(char* transport_str);
int mcp_server_recv(mcp_server* s, char* out, size_t cap, int timeout_ms);
int mcp_server_send(mcp_server* s, const char* method, const char* params_json);
void mcp_server_destroy(mcp_server* s);
void mcp_server_run(mcp_server* server);

stdio_child mcp_spawn_server(const char *server_exe); // sdtio helper function for launching server as subprocess