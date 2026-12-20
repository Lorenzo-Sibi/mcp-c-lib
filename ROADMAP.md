# Roadmap to v0.1.0

**Stdio is the only transport for now.** Start Streamable HTTP only after both
the server and the client implement the [MCP 2026-07-28 base protocol](https://modelcontextprotocol.io/specification/2026-07-28/basic)
and pass the [stdio checks below](#base-protocol-checks-over-stdio). The memory
example exercises the same core directly and adds no transport.

Keep the default build efficient on Linux and macOS. Share optimizations such
as fewer copies across platforms. Put device-specific memory limits behind the
[embedded profile](mcp_config.h). Keep jsmn until a replacement
demonstrates comparable correctness and better size, stack or execution time
on the same inputs.

| Milestone | Completion criteria |
| --- | --- |
| v0.0.1 - Host build | C99 library, tests, sanitizers, Linux and macOS CI configuration and host measurements with `make footprint`. |
| v0.0.2 - Portable core | Build and test the core without POSIX headers, descriptors or subprocesses. Run the same message handling over stdio. |
| v0.0.3 - Memory | Allow caller-owned storage, bound parsing and recover from oversized input. |
| v0.0.4 - Protocol over stdio | Complete the server first, then the client. Verify both against independent peers and each other. |
| v0.0.5 - ESP32 | Build an ESP-IDF example, exercise a device tool over stdio and measure resource use on hardware. |
| v0.1.0 - First public release | Reproduce the demo from a clean checkout. Publish the API guide, supported features, limitations and hardware measurements. |

## v0.0.3 - Memory

- [x] Support caller-owned server and client storage, reusable tokens and
  output buffers. Keep the host constructors. `make test-no-heap` checks
  initialization, registration, dispatch, teardown and reuse.
- [x] Parse requests once. Pass borrowed argument slices and reuse the tokens
  for member lookup. Measure the server call chain on the host with
  `make footprint` and `make PROFILE=embedded footprint`.
- [x] Bound bytes, token count and nesting. Test exact limits and one over each
  limit. Reject malformed input before invoking a tool.
- [x] Distinguish rejected stdio lines from fatal I/O errors. Test a valid
  request after an oversized line in the same echo server process.

The current server handles `server/discover`, `tools/list` and synchronous
`tools/call`. The client returns raw lines. Full response handling and
message patterns are next.

## v0.0.4 - Server first

Work in small, independently testable steps. Keep protocol logic in the core,
with framing, process lifetime and byte I/O in the stdio adapter.

1. **Requests and errors.** Check UTF-8, JSON syntax and JSON-RPC envelopes.
   Preserve integer and string IDs, including on errors when readable. Cover
   parse errors, invalid requests, unknown methods, invalid params and internal
   errors. Never reply to notifications or dispatch a malformed call.
2. **Discovery and versioning.** Test [discovery](https://modelcontextprotocol.io/specification/2026-07-28/server/discover)
   and direct calls in either order. Validate metadata on every request without
   carrying capabilities between requests. Test missing metadata (`-32602`),
   [unsupported versions](https://modelcontextprotocol.io/specification/2026-07-28/basic/versioning)
   (`-32022` with `supported` and `requested`) and missing required client
   capabilities (`-32021`). Advertise only implemented features. Include
   `resultType` and server identity in results.
3. **Tools.** Harden the existing [tool API](https://modelcontextprotocol.io/specification/2026-07-28/server/tools).
   Test a stable catalog, empty lists, [cache hints](https://modelcontextprotocol.io/specification/2026-07-28/server/utilities/caching)
   and optional [pagination](https://modelcontextprotocol.io/specification/2026-07-28/server/utilities/pagination)
   with invalid cursors. Define how callers validate inputs and structured
   outputs against schemas, including the default JSON Schema 2020-12 dialect.
   Never fetch remote references automatically. Distinguish JSON-RPC failures
   from tool execution errors returned with `isError: true`.
4. **Work in progress.** Add bounded in-flight state and cooperative callbacks
   so stdio can receive [cancellation](https://modelcontextprotocol.io/specification/2026-07-28/basic/patterns/cancellation)
   during a call. Test cleanup, cancellation races and [progress](https://modelcontextprotocol.io/specification/2026-07-28/basic/patterns/progress)
   only for requests with a progress token. Avoid mandatory threads.
5. **Multi-round-trip requests.** Return [`input_required`](https://modelcontextprotocol.io/specification/2026-07-28/basic/patterns/mrtr)
   with `inputRequests` only for supported client capabilities. Validate the
   follow-up inputs and any `requestState` before committing side effects.
   Servers never initiate JSON-RPC requests.
6. **Subscriptions.** Handle [`subscriptions/listen`](https://modelcontextprotocol.io/specification/2026-07-28/basic/patterns/subscriptions)
   with bounded storage. Acknowledge each subscription before its events.
   Test interleaved IDs, unsupported selections, teardown and process exit.

## v0.0.4 - Client

- [ ] Decode success, error and notification messages without I/O. Distinguish
  `complete` from `input_required`. Treat absent `resultType` as `complete`
  and reject unknown result types. Never answer a server request.
- [ ] Match replies by ID and type across out-of-order requests. Bound pending
  entries and handle duplicate, unknown and late IDs, including ID wraparound.
- [ ] Expose discovery, capabilities and version errors. Surface incompatible
  versions without silently replaying a tool call. Test direct requests too.
- [ ] Route progress by token and subscription events by subscription ID.
  Support per-request deadlines, cancellation and cleanup on EOF.
- [ ] Resume a multi-round-trip call with a fresh ID, `inputResponses` and any
  returned `requestState`. Bound retries and let the application decline input.

## Base protocol checks over stdio

Before starting Streamable HTTP, run the following against the same protocol
revision. Record peer versions and reproducible commands.

- [ ] Run our server with an independent client and our client with an
  independent server. Check discovery, a direct call, matching IDs, error
  responses, missing capabilities and version mismatch.
- [ ] Exercise the [message patterns](https://modelcontextprotocol.io/specification/2026-07-28/basic/patterns)
  between our endpoints. Interleave responses, progress and subscriptions,
  complete a request that needs input and cancel an active request.
- [ ] Verify [stdio framing](https://modelcontextprotocol.io/specification/2026-07-28/basic/transports/stdio)
  with split and coalesced lines, UTF-8, clean stdout, EOF and child shutdown.
  Run these tests alongside the isolated core tests and sanitizers.

Resources, prompts, completion and extensions can follow separately. They are
optional features and do not block the transport decision.

## v0.0.5 - ESP32 measurements

Start with four tools and separate 2 KiB receive and transmit buffers. Target
zero core heap allocations, under 4 KiB of core RAM excluding I/O buffers and
stack, under 2 KiB of core stack and under 30 KiB of additional flash. Verify
on the board with an independent client and repeat 100,000 calls to check
for memory growth. Measure protocol processing separately from stdio and
callback time. Host profile results alone cannot establish these figures.

## v0.1.0 - Release checklist

- [ ] Publish a README covering the build, examples and current limits.
- [ ] Publish a short contribution guide.
- [ ] Choose a C linter and document how to run it.
- [ ] Run the examples from a clean checkout and publish the supported API,
  interoperability results and ESP32 measurements.
