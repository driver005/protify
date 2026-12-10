<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/panda-sunset.gif">
    <img src="docs/images/panda-sunrise.gif" alt="Panda sitting on a bench at the beach, watching the sun over the sea" width="360">
  </picture>
</p>

# protify

C++26 HTTP/2 server stack. Bazel build. Small modules, clear seams.

## Build

```sh
bazel build //...
bazel test //...
```

Run the demo:

```sh
bazel run //include/sdk:hello_server -- 127.0.0.1 8443
```

## What it does

- HTTP/2 + TLS, HPACK/QPACK, flow control
- Router + middleware
- Runtime plugin ABI
- JSON and SQL serde formats
- Postgres backend
- Server and client SDK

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

Transport lives in `include/io`. Routing in `include/router`. Contracts in
`include/interfaces`. Everything else is a plugin.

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

`PluginRegister` is the only registry.

## SQL

```text
serde::Sql -> SQL text -> database_postgres -> Postgres
```

`plugin/database_postgres` implements `IDatabase`: `create`, `query`, `insert`,
`update`, `remove`. It links libpq through Bazel.

## Layout

```text
include/io/                 sockets, HTTP/2, HPACK/QPACK, QUIC
include/router/             route tree, middleware, dispatch
include/interfaces/         request, response, serde, database
include/serde/              metadata, serializers, SQL builders
include/sdk/                server and client SDK
include/plugin/             plugin ABI and runtime
plugin/                     http2, serde, SQL, Postgres plugins
test/                       unit and e2e tests
```

## Status

Working core. HTTP/2 and serde are the most complete. SQL and Postgres are early.
