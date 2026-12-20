.PHONY: test test-core check-opaque test-no-heap sanitize footprint

test-core: $(CORE_TESTS) | check-opaque
test: $(TESTS) | check-opaque
test-core test:
	@set -e; \
	if [ -t 1 ] && [ -t 2 ] && [ -z "$$NO_COLOR" ] && [ "$$TERM" != dumb ]; then \
		export MCP_TEST_COLOR=1; \
	fi; \
	printf '\nmcp-c-lib  |  %s  |  %s suites\n' '$(PROFILE)' '$(words $^)'; \
	printf '%s\n' '--------------------------------'; \
	for suite in $^; do \
		case "$$suite" in \
			*/e2e_stdio_test) "$$suite" "$(BIN_DIR)/echo_server" ;; \
			*) "$$suite" ;; \
		esac; \
	done; \
	printf '%s\n' '--------------------------------' 'All tests passed'

# A pointer to mcp_server must compile, but sizeof(mcp_server) must fail.
check-opaque: tests/opaque_server_compile_fail.c
	@$(COMPILE) -DMCP_TEST_OPAQUE_CONTROL -fsyntax-only $<
	@if $(COMPILE) -fsyntax-only $< 2>/dev/null; then \
		echo "expected mcp_server to be an incomplete type" >&2; exit 1; \
	fi

NM ?= nm
HEAP_SYMBOLS = (^|[[:space:]])_?(malloc|calloc|realloc|free)$$
test-no-heap: $(BIN_DIR)/memory_test
	@$(NM) -u $(NO_HEAP_OBJS) > $(BIN_DIR)/static-core-symbols.txt
	@if grep -E '$(HEAP_SYMBOLS)' $(BIN_DIR)/static-core-symbols.txt; then \
		echo "unexpected heap reference in static core" >&2; exit 1; \
	fi
	@$<

SANITIZERS = -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
sanitize:
	$(MAKE) BIN_DIR=$(BIN_DIR)/sanitize CFLAGS="$(CFLAGS) -O1 -g $(SANITIZERS)" test

SIZE ?= size
REPORT_DIR = $(BIN_DIR)/footprint
REPORT_OBJS = $(addprefix $(REPORT_DIR)/,$(notdir $(LIB_OBJS)))
footprint:
	$(MAKE) -B BIN_DIR=$(REPORT_DIR) CFLAGS="$(CFLAGS) -fstack-usage" lib
	$(COMPILE) -fstack-usage -c examples/echo_server.c -o $(REPORT_DIR)/echo-example.o
	$(SIZE) $(REPORT_OBJS)
	cat $(REPORT_OBJS:.o=.su) $(REPORT_DIR)/echo-example.su
