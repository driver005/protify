<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/panda-sunset.gif">
    <img src="docs/images/panda-sunrise.gif" alt="Panda sitting on a bench at the beach, watching the sun over the sea" width="360">
  </picture>
</p>

# protify

`protify` is a C++26 HTTP/2 server stack built as a Bazel workspace.

It is split into modules rather than layers of indirection: transport in `include/io/`,
routing in `include/router/`, request and response contracts in `include/interfaces/`,
and wire formats or database backends as plugins under `plugin/`.

The goal is not to hide the seams. The goal is to make them obvious.

## What is here

- HTTP/2 server and client stack with HPACK/QPACK, flow control, and TLS.
- A router with middleware, route trees, and redirects.
- A plugin ABI that loads `.so` files at runtime.
- A serde layer with JSON, TOML, and SQL text formats.
- A Postgres database backend.
- An SDK with a route builder, standalone server, and async client.
- GoogleTest suites and end-to-end HTTP/2 tests.

## Build

Bazel 9.2.0, Clang, C++26 modules.

```sh
bazel build //...
bazel test //...
```

Run the sample server:

```sh
bazel run //include/sdk:hello_server -- 127.0.0.1 8443
```

The server generates a local TLS certificate on first run.

## Architecture

```mermaid
flowchart LR
    Client["HTTP/2 client"] -->|TLS| Socket["include/io<br/>sockets + TLS"]
    Socket --> HTTP2["include/io/layer/http2"]
    HTTP2 --> Router["include/router"]
    Router --> Handler["include/sdk handler"]
    Handler --> Serde["serde format"]
    Serde --> JSON["plugin/serde_json"]
    Serde --> SQL["plugin/serde_sql_postgres"]
    SQL --> DB["plugin/database_postgres"]
    Plugins["plugin runtime"] -. loads .so .-> HTTP2
    Plugins -. loads .so .-> JSON
    Plugins -. loads .so .-> SQL
    Plugins -. loads .so .-> DB
```

Requests move through four broad pieces:

1. `include/io/` owns sockets, buffering, TLS, HTTP/2 frames, and the wire.
2. `include/router/` turns a request into a handler call.
3. `include/sdk/` gives application code a small route-building surface.
4. `plugin/` adds protocol backends, serde formats, and storage backends at runtime.

The interfaces module is the boundary. If a piece needs to cross a plugin or an
SDK edge, it lives in `include/interfaces/`.

## Request path

```mermaid
sequenceDiagram
    participant C as Client
    participant H as HTTP/2
    participant R as Router
    participant S as Handler
    participant F as Serde
    C->>H: HEADERS + DATA
    H->>R: dispatch
    R->>S: handler
    S->>F: serialize(accept, value)
    F-->>S: bytes
    S-->>H: response
    H-->>C: HEADERS + DATA
```

A request is parsed by the HTTP/2 layer, dispatched through the router, handled
by application code, serialized through the selected serde format, and framed
back onto the connection.

No JSON fallback is compiled into the host. If the requested format plugin is
not loaded, the request fails instead of quietly guessing.

## Plugins

```mermaid
flowchart TB
    Register["plugin::PluginRegister"]
    JSON["serde_json.so"]
    SQL["serde_sql_postgres.so"]
    DB["database_postgres.so"]
    HTTP2["http2.so"]
    JSON --> Register
    SQL --> Register
    DB --> Register
    HTTP2 --> Register
    Register --> Ser["Ser facade"]
    Register --> Service["CONGELADO_SERVICE_DATABASE"]
```

Plugins implement one capability and register with the host:

```text
CONGELADO_CAP_PROTOCOL  -> HTTP/2 transport
CONGELADO_CAP_SERDE     -> JSON, SQL text, future formats
CONGELADO_CAP_STORAGE   -> Postgres and future databases
```

`plugin::PluginRegister` is the one process-wide register. It stores the loaded
plugin instance and the capability-specific interface handle.

There is no per-interface registry.

## Serde and SQL

JSON is a dynamic `ISerdeFormat` plugin:

```text
plugin/serde_json
    content type: application/json
```

SQL text is also an `ISerdeFormat` plugin:

```text
plugin/serde_sql_postgres
    content type: application/sql+postgres
```

The host-side SQL builder turns a reflected model into a `SqlRequest`:

```cpp
auto request = serde::Sql::describe<Record>("create_table");
```

The SQL plugin turns that request into Postgres SQL text. The database plugin
executes it through `interfaces::IDatabase`.

```text
serde::Sql  -> SQL text -> database_postgres -> Postgres
```

## Database

`plugin/database_postgres` implements `interfaces::IDatabase`:

```text
create   CREATE TABLE / DDL
query    SELECT, returns rows as JSON
insert   INSERT
update   UPDATE
remove   DELETE
```

It links libpq through Bazel:

```python
"@postgres//:libpq"
```

If a configured connection fails during startup, plugin startup fails. It does
not silently pretend the database is available.

## Layout

```text
include/io/                 sockets, buffering, HTTP/2, HPACK/QPACK, QUIC
include/router/             route tree, middleware, dispatch
include/interfaces/         request, response, serde, database contracts
include/serde/              metadata, serializers, SQL builders
include/sdk/                protify server and client SDK
include/plugin/             plugin ABI and runtime
plugin/http2/               dynamic HTTP/2 protocol plugin
plugin/serde_json/          application/json format
plugin/serde_sql_postgres/  application/sql+postgres format
plugin/database_postgres/   Postgres IDatabase backend
test/                       unit and end-to-end tests
third_party/                toolchain and external build helpers
```

## Tests

```sh
bazel test //...
```

The suite covers interfaces, routing, serde, the queue, telemetry, and
end-to-end HTTP/2 behavior. Plugin loader tests load the real `.so` files and
check their ABI handles.

## Status

This is a working core, not a finished framework. The HTTP/2 and serde paths are
the most developed. The SQL builder and Postgres backend are usable, but still
early. Expect the plugin surface to grow as more backends arrive.
