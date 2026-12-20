CC = gcc
CFLAGS = -Wall -Wextra -O2 -I.
AR = ar

BINDIR = bin
LIB_OBJS = transport.o spawn.o json.o rpc.o server.o client.o
LIB_STATIC = $(BINDIR)/libmcp.a
EXAMPLE_BIN = $(BINDIR)/stdio_demo
ECHO_EXAMPLE_BIN = $(BINDIR)/echo_server
TEST_BIN = $(BINDIR)/test_mcp
JSON_TEST_BIN = $(BINDIR)/json_test
SERVER_TEST_BIN = $(BINDIR)/server_dispatch_test
E2E_TEST_BIN = $(BINDIR)/e2e_stdio_test
OPAQUE_SERVER_TEST_BIN = $(BINDIR)/opaque_server_compile_fail.checked
TEST_BINS = $(TEST_BIN) $(JSON_TEST_BIN) $(SERVER_TEST_BIN) $(E2E_TEST_BIN) $(OPAQUE_SERVER_TEST_BIN)

.PHONY: all clean test

all: $(LIB_STATIC) $(EXAMPLE_BIN) $(ECHO_EXAMPLE_BIN) $(TEST_BINS)

$(BINDIR):
	mkdir -p $(BINDIR)

spawn.o: spawn.c mcp.h mcp_stdio.h server.h
	$(CC) $(CFLAGS) -c spawn.c -o $@

transport.o: transport.c transport.h mcp_stdio.h mcp_stdio_internal.h status.h
	$(CC) $(CFLAGS) -c transport.c -o $@

server.o: server.c server.h transport.h rpc.h status.h
	$(CC) $(CFLAGS) -c server.c -o $@

client.o: client.c mcp.h transport.h status.h
	$(CC) $(CFLAGS) -c client.c -o $@

json.o: json.c json.h json_internal.h mcp_config.h third_party/jsmn/jsmn.h
	$(CC) $(CFLAGS) -c json.c -o $@

rpc.o: rpc.c rpc.h json.h status.h
	$(CC) $(CFLAGS) -c rpc.c -o $@

$(LIB_OBJS): mcp_config.h

$(LIB_STATIC): $(LIB_OBJS) | $(BINDIR)
	$(AR) rcs $@ $^

$(EXAMPLE_BIN): examples/stdio_demo.c $(LIB_OBJS) | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $^

$(ECHO_EXAMPLE_BIN): examples/echo_server.c $(LIB_OBJS) | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $^

$(TEST_BIN): tests/stdio_test.c $(LIB_OBJS) | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $^

$(JSON_TEST_BIN): tests/json_test.c json.o rpc.o | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $^

$(SERVER_TEST_BIN): tests/server_dispatch_test.c $(LIB_OBJS) | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $^

$(E2E_TEST_BIN): tests/e2e_stdio_test.c $(ECHO_EXAMPLE_BIN) | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ tests/e2e_stdio_test.c

$(OPAQUE_SERVER_TEST_BIN): tests/opaque_server_compile_fail.c server.h | $(BINDIR)
	if $(CC) $(CFLAGS) -c tests/opaque_server_compile_fail.c -o $(BINDIR)/opaque_server_compile_fail.o 2>$(BINDIR)/opaque_server_compile_fail.err; then \
		cat $(BINDIR)/opaque_server_compile_fail.err; \
		echo "expected mcp_server internals to be opaque"; \
		rm -f $(BINDIR)/opaque_server_compile_fail.o; \
		exit 1; \
	else \
		rm -f $(BINDIR)/opaque_server_compile_fail.o $(BINDIR)/opaque_server_compile_fail.err; \
		touch $@; \
	fi

test: $(TEST_BINS)
	$(TEST_BIN)
	$(JSON_TEST_BIN)
	$(SERVER_TEST_BIN)
	$(E2E_TEST_BIN)

clean:
	rm -f $(LIB_OBJS) mcp.o mcp-client.o
	rm -rf $(BINDIR)
