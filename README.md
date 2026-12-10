<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/images/panda-sunset.gif">
    <img src="docs/images/panda-sunrise.gif" alt="Panda sitting on a bench at the beach, watching the sun over the sea" width="360">
  </picture>
</p>

# protify

C++26 protocol server stack. Bazel build. Small modules, clear seams.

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

- Protocol + TLS, HPACK/QPACK, flow control
- Router + middleware
- Runtime plugin ABI
- JSON serde format
- Postgres backend
- Server and client SDK

## Architecture

<p align="center">
  <img src="docs/images/architecture.svg" alt="protify architecture" width="420">
</p>

Transport lives in `include/io`. Routing in `include/router`. Contracts in
`include/interfaces`. Everything else is a plugin.

## Request path

<p align="center">
  <img src="docs/images/request-path.svg" alt="protify request path" width="760">
</p>

## Plugin model

<p align="center">
  <img src="docs/images/plugins.svg" alt="protify plugin model" width="760">
</p>

`PluginRegister` is the only registry.

## Layout

```text
include/io/                 sockets, protocol, HPACK/QPACK, QUIC
include/router/             route tree, middleware, dispatch
include/interfaces/         request, response, serde, database
include/serde/              metadata and serializers
include/sdk/                server and client SDK
include/plugin/             plugin ABI and runtime
plugin/                     protocol, serde, and database plugins
test/                       unit and e2e tests
```

## Status

Working core. Protocol and serde are the most complete. Postgres is early.
