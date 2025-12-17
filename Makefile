CC = gcc
CFLAGS = -Wall -Wextra -O2

BINDIR = bin/

all: mcp

mcp: mcp.c
	$(CC) $(CFLAGS) -o $(BINDIR)mcp mcp.c

clean:
	rm -f $(BINDIR)*