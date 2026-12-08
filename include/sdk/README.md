# protify SDK

Small, standalone surface over the HTTP/2 stack: route builder, TLS server lifecycle, and an
async client. No plugin host, no config file, no generated code.

```cpp
import protify;

int main()
{
    protify::Server server{};
    server.get("/health", [](protify::Request&, protify::Response& res)
    {
        res.json(R"({"status":"ok"})");
    });
    return server.listen(); // blocks, SIGINT/SIGTERM shuts down
}
```

## Server

```cpp
protify::ServerOptions options;
options.address = "127.0.0.1";
options.port = 8443;
options.cert = "server.crt";   // optional: generated when empty
options.key = "server.key";
options.threads = 4;           // 0 = hardware_concurrency

protify::Server server{options};
server.use(middleware);        // global, runs before the route trie
server.get("/", handler);
server.post("/users", handler);
server.start();                // non-blocking
server.stop();
```

Handlers receive `protify::Request` and `protify::Response`. `Response::text()`, `json()`, and
`redirect()` send immediately; manual `status()/header()/body()` chains are flushed automatically
when the handler returns.

Paths support `:param` and `*` segments and duplicate scopes merge at build time.

## Client

```cpp
protify::Client client{{.address = "127.0.0.1", .port = 8443, .verify_peer = false}};

auto sent = client.get("/health", [](std::expected<protify::ResponseData, std::string> result)
{
    if (result) {
        std::println("{} {}", protify::status_code(result->status), result->body);
    }
});
```

Construction connects and waits for the TLS handshake. Each request takes a callback that runs
once on a contract worker thread. Do not block inside it and do not destroy the client from it.

## Build

```sh
bazel build //include/sdk/...
bazel test //include/sdk:sdk_e2e
```

Example binaries: `bazel run //include/sdk:hello_server` and `bazel run //include/sdk:health_client -- 127.0.0.1 8443`.
