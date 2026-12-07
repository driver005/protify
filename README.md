# web_server

Self-contained Bazel workspace for the HTTP server only. Everything Bazel needs lives here:
`MODULE.bazel`, `WORKSPACE.bazel`, `.bazelrc`, `bazel/`, `third_party/`, `toolchain/`, the
HTTP/2 stack, router, plugin host, and the modules they import. Nothing here is Rust; the
Rust port lives in `../rust/`.

| Path | Was | Contents |
|---|---|---|
| `io/` | `include/io/` | buffering, socket engines, HTTP/2 layer, HPACK/QPACK, QUIC codec, ping extension |
| `router/` | `include/core/router/` | route trie, middleware, handler dispatch, redirects |
| `http2/` | `plugins/protocol/http2/` | dynamic HTTP/2 protocol plugin |
| `tests/` | `test/http2/` | HTTP/2 end-to-end harness |
| `include/` | `include/` | only the modules the server needs: interfaces, shared, utils, plugin host, core config/contracts/error/events/logger/otel/serde |

Module names and C++ imports are unchanged: only Bazel packages moved to `//web_server/...`.
Interfaces for requests, responses and dispatch stay in `include/interfaces/io/` because the
`interfaces` C++ module is a single Bazel target spanning that directory.

Build from this directory:

```sh
cd web_server
bazel build //...
bazel test //...
```

From the repository root, `make build`, `make test`, `make fmt` and `make lint` already
change into `web_server/`.
