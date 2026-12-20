#ifndef MCP_TEST_REPORT_H
#define MCP_TEST_REPORT_H

#include <stdio.h>
#include <stdlib.h>

static int test_report(const char *suite, int status)
{
    const char *color = getenv("MCP_TEST_COLOR") ? (status ? "\033[31m" : "\033[32m") : "";
    fprintf(status ? stderr : stdout, "  %s[%s]%s  %s\n",
            color, status ? "FAIL" : "PASS", *color ? "\033[0m" : "", suite);
    return status;
}

#endif
