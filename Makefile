CC = gcc
CFLAGS = -Wall -Wextra -O2 -I.
AR = ar

BINDIR = bin
LIB_OBJS = mcp.o
LIB_STATIC = $(BINDIR)/libmcp.a
EXAMPLE_BIN = $(BINDIR)/stdio_demo
TEST_BIN = $(BINDIR)/test_mcp

.PHONY: all clean test

all: $(LIB_STATIC) $(EXAMPLE_BIN) $(TEST_BIN)

$(BINDIR):
	mkdir -p $(BINDIR)

mcp.o: mcp.c mcp.h transport.h message.h status.h
	$(CC) $(CFLAGS) -c mcp.c -o $@

$(LIB_STATIC): $(LIB_OBJS) | $(BINDIR)
	$(AR) rcs $@ $^

$(EXAMPLE_BIN): examples/stdio_demo.c $(LIB_OBJS) | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $^

$(TEST_BIN): tests/stdio_test.c $(LIB_OBJS) | $(BINDIR)
	$(CC) $(CFLAGS) -o $@ $^

test: $(TEST_BIN)
	$(TEST_BIN)

clean:
	rm -f $(LIB_OBJS)
	rm -rf $(BINDIR)