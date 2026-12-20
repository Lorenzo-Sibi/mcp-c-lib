# Build profiles
PROFILE ?= host
ifeq ($(PROFILE),host)
BIN_DIR = bin
CFLAGS ?= -O2
else ifeq ($(PROFILE),embedded)
BIN_DIR = bin/embedded
CFLAGS ?= -Os
PROFILE_FLAGS = -DMCP_EMBEDDED=1
FRAME_LIMIT ?= 2048
LIB_WARNINGS = -Wconversion -Wsign-conversion -Wshadow -Wcast-qual -Wvla \
               -Wformat=2 -Wframe-larger-than=$(FRAME_LIMIT)
else
$(error Unknown PROFILE '$(PROFILE)'. Choose host or embedded)
endif

WARNINGS = -Wall -Wextra -Wpedantic -Wstrict-prototypes -Wmissing-prototypes
COMPILE = $(CC) -I. $(PROFILE_FLAGS) $(CPPFLAGS) -std=c99 $(WARNINGS) $(CFLAGS)
DEPS = -MMD -MP -MF $@.d -MT $@

# Build targets
NO_HEAP_OBJS = $(addprefix $(BIN_DIR)/,json.o rpc.o server.o client.o)
CORE_OBJS = $(NO_HEAP_OBJS) $(BIN_DIR)/server_alloc.o
LIB_OBJS = $(CORE_OBJS) $(addprefix $(BIN_DIR)/,transport.o mcp_stdio.o spawn.o)
CORE_LIB = $(BIN_DIR)/libmcp_core.a
LIB = $(BIN_DIR)/libmcp.a

EXAMPLES = $(addprefix $(BIN_DIR)/,memory_demo stdio_demo echo_server)
CORE_TESTS = $(addprefix $(BIN_DIR)/,json_test server_dispatch_test core_test memory_test)
TESTS = $(CORE_TESTS) $(BIN_DIR)/test_mcp $(BIN_DIR)/e2e_stdio_test

.PHONY: all core lib clean
all: core lib $(EXAMPLES) $(TESTS)
core: $(CORE_LIB)
lib: $(LIB)

$(BIN_DIR):
	mkdir -p $@

$(BIN_DIR)/%.o: %.c Makefile $(BIN_DIR)/.flags
	$(COMPILE) $(LIB_WARNINGS) $(DEPS) -c $< -o $@

# Replace each archive to drop obsolete objects.
$(CORE_LIB): $(CORE_OBJS)
$(LIB): $(LIB_OBJS)
$(CORE_LIB) $(LIB):
	$(AR) rcs $@.tmp $^
	mv $@.tmp $@

$(BIN_DIR)/memory_demo: examples/memory_demo.c $(CORE_LIB)
$(BIN_DIR)/stdio_demo:  examples/stdio_demo.c $(LIB)
$(BIN_DIR)/echo_server: examples/echo_server.c $(LIB)

$(BIN_DIR)/json_test:            tests/json_test.c $(CORE_LIB)
$(BIN_DIR)/server_dispatch_test: tests/server_dispatch_test.c $(CORE_LIB)
$(BIN_DIR)/core_test:            tests/core_test.c $(CORE_LIB)
$(BIN_DIR)/memory_test:          tests/memory_test.c $(NO_HEAP_OBJS)
$(BIN_DIR)/test_mcp:             tests/stdio_test.c $(LIB)
$(BIN_DIR)/e2e_stdio_test:       tests/e2e_stdio_test.c $(LIB) | $(BIN_DIR)/echo_server

# The .d files also list headers and SDK metadata. Keep only build inputs.
$(EXAMPLES) $(TESTS):
	$(COMPILE) $(DEPS) $(LDFLAGS) -o $@ $(filter %.c %.o %.a,$^) $(LDLIBS)

clean:
	rm -f $(notdir $(LIB_OBJS)) mcp.o mcp-client.o
	rm -rf $(BIN_DIR)

# Rebuild on changes to compiler flags or included headers.
BUILD_FLAGS := $(strip $(COMPILE) $(LIB_WARNINGS) $(LDFLAGS) $(LDLIBS))
ifneq ($(BUILD_FLAGS),$(shell cat $(BIN_DIR)/.flags 2>/dev/null))
.PHONY: $(BIN_DIR)/.flags
endif
$(BIN_DIR)/.flags: export MCP_BUILD_FLAGS = $(BUILD_FLAGS)
$(BIN_DIR)/.flags: | $(BIN_DIR)
	@printf '%s\n' "$$MCP_BUILD_FLAGS" > $@

include tests/checks.mk
-include $(addsuffix .d,$(LIB_OBJS) $(EXAMPLES) $(TESTS))
