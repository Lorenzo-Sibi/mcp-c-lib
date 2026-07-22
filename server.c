#include "mcp.h"


/* Server base APIs Implementation */


mcp_server* mcp_server_create(char *transport_str) {
    mcp_server* s = (mcp_server*)malloc(sizeof(mcp_server)); // TODO: malloc error handling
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

void mcp_server_destroy(mcp_server *s) {
    if(!s) return;
    s->transport->vtbl->close(s->transport);
    free(s->transport);
    free(s);
}

int mcp_server_recv(mcp_server *s, char *out, size_t cap, int timeout_ms) {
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

int mcp_server_send(mcp_server *s, const char *method, const char *params_json) {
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

void mcp_server_run(mcp_server *s) {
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
    mcp_server* server; // TODO: remove when implemented execl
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


int main() {
    return 0;
}