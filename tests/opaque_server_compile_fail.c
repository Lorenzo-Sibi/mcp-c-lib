#include "server.h"

/* The control build verifies that the header and the public type are usable. */
int main(void)
{
#ifdef MCP_TEST_OPAQUE_CONTROL
    (void)sizeof(mcp_server *);
#else
    (void)sizeof(mcp_server);
#endif
    return 0;
}
