// Author: Lorenzo Sibi

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>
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

mcp_Server* mcp_server_create(char* transport_str);