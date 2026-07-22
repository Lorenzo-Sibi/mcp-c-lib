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
#include "server.h"


typedef struct {
    mcp_transport* transport;
    int next_msg_id;
} mcp_client;

/* Client APIs */
mcp_client* mcp_client_create(char* transport_str);
int mcp_client_send(mcp_client* c, const char* method, const char* params_json);
int mcp_client_recv(mcp_client* c, char* out, size_t cap, int timeout_ms);
void mcp_client_destroy(mcp_client* c);
