// Author: Lorenzo Sibi

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include "mcp.h"

/* Client base APIs Implementation */

mcp_Client* mcp_client_create(char* transport_str) {
    mcp_Client* c = (mcp_Client*)malloc(sizeof(mcp_Client));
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

void mcp_client_destroy(mcp_Client* c) {
    if(!c) return;
    c->transport->vtbl->close(c->transport);
    free(c->transport);
    free(c);
}

int mcp_client_send(mcp_Client* c, const char* method, const char* params_json) {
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

int mcp_client_recv(mcp_Client *c, char *out, size_t cap, int timeout_ms) {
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

/* Server base APIs Implementation */

mcp_Server* mcp_server_create(char *transport_str) {
    mcp_Server* s = (mcp_Server*)malloc(sizeof(mcp_Server)); // TODO: malloc error handling
    mcp_transport *transport = NULL;
    if (strncmp(transport_str, STDIO_TRANS, 5) == 0) {
        transport = create_server_transport_stdio();
    } else if (strncmp(transport_str, HTTP_TRANS, 4)) {
        //transport = create_server_transport_http();
    }    
    s->transport = transport;
    s->next_msg_id = 1;
    return s;
}

void mcp_server_destroy(mcp_Server *s) {
    if(!s) return;
    s->transport->vtbl->close(s->transport);
    free(s->transport);
    free(s);
}

int mcp_server_recv(mcp_Server *s, char *out, size_t cap, int timeout_ms) {
    if(!s || !out || cap == 0) return MCP_ERROR;
    int result = s->transport->vtbl->recv_line(s->transport, out, cap, timeout_ms);
    if(result == MCP_ERROR) {
        perror("server recv");
        return result;
    }
    fprintf(stderr, "[S] Received (%d bytes): %s", result, out);
    if(result == 0) fprintf(stderr, "\n");
    return result;
}

int mcp_server_send(mcp_Server *s, const char *method, const char *params_json) {
    if(!s || !method) return -1;
    char buffer[1024];
    char* content;
    if (!params_json) content = "{\"jsonrpc\":\"2.0\",\"id\":%d,\"result\":{}}\n";
    else content = "{\"jsonrpc\":\"2.0\",\"id\":%d,\"result\":{}}\n";

    int n = snprintf(buffer, sizeof(buffer), content, s->next_msg_id++, params_json);
    
    if(n > 0 && (size_t)n < sizeof(buffer)) {
        int result = s->transport->vtbl->send(s->transport, buffer, (size_t)n, 5000);
        fprintf(stderr, "[S] Sending (%d bytes): %s", result, buffer);
        return result;
    }
    return -1;
}

void mcp_server_run(mcp_Server *s) {
    s->transport->vtbl->open(s->transport, NULL);
    int res = 1;

    while (res > 0) {
        char msg[256] = { 0 };
        res = mcp_server_recv(s, msg, sizeof(msg), 5000);
        sleep(1);
        if (res > 0) mcp_server_send(s, "ping", NULL);
    }
}

stdio_child mcp_spawn_server(const char *server_exe) {
    (void)server_exe;
    mcp_Server* server; // TODO: remove when implemented execl
    int c2s[2]; // Client -> Server  Pipe fd
    int s2c[2]; // Server -> Client  Pipe fd
    if (pipe(c2s) != 0 || pipe(s2c) != 0) {
        perror("pipe");
        exit(EXIT_FAILURE);
    }

    pid_t pid = fork();
    if (pid < 0) {
        perror("fork"); 
        exit(EXIT_FAILURE);
    }
    
    if (pid == 0) { // child (Server)
        if (!(server = mcp_server_create("stdio"))) { // TODO: move this into the execl
            fprintf(stderr, "Error. Unable to create the server.");
            exit(1);
        }
        
        dup2(c2s[0], STDIN_FILENO);
        dup2(s2c[1], STDOUT_FILENO);

        close(c2s[0]); close(c2s[1]);
        close(s2c[0]); close(s2c[1]);
        
        mcp_server_run(server); // TODO: should be changed with an execl ...
        _exit(127);
    }

    close(c2s[0]);
    close(s2c[1]);
    
    stdio_child ch = {
        .to_child_w = c2s[1],
        .from_chlid_r = s2c[0],
        .pid = pid,
    };

    return ch;
}

int main(void) {
    
    mcp_Client* client = mcp_client_create("stdio");
    
    stdio_child ch = mcp_spawn_server(NULL);
    
    mcp_transport_stdio_bind_fds(client->transport, ch.from_chlid_r, ch.to_child_w, 1, 1);
    if (client->transport->vtbl->open(client->transport, NULL) != 0) {
        fprintf(stderr, "transport open failed\n");
        exit(1);
    }
    
    char msg[256];
    mcp_client_send(client, "ping", NULL);
    sleep(2);
    mcp_client_recv(client, msg, sizeof(msg), 5000);

    client->transport->vtbl->close(client->transport);
    
    int status;
    waitpid(ch.pid, &status, 0);
    if(WIFEXITED(status)) fprintf(stderr, "[C] Server process exited with code %d\n", WEXITSTATUS(status));

    mcp_client_destroy(client);
    return 0;
}
