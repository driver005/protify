# Code conventions

## Services and dependencies

- Do not hide runtime services behind static methods or file-local globals.
- Inject service instances explicitly; avoid nullable no-op reference wrappers.
- Do not add free helper bags or detail namespaces for runtime helpers.
- Do not use `friend class` to grant service access; expose a public constructor/API.
- Do not put nested structs inside service classes; give each type its own file.
- Keep one class/struct/enum per file where practical.

## Module layout

- Folder `base.cppm` files aggregate folder partitions with `export import :name;`.
- Partition imports inside the same module use `:name` syntax.
- Each domain folder is its own module where it has no cycle with parent services:
  - `cache` module -> `cache:counter`, `cache:histogram`
  - `generator` module -> `generator:ids`
  - `span` module -> `span:scoped`, `span:stack`, `span:new_span`
- `new` is a C++ keyword, so the new-span partition is `span:new_span` even though
  the file is `span/new.cppm`.
- `otel/` remains partitions of the `telemetry` module so the service can import
  `telemetry:registry`.

## Telemetry

- `include/telemetry/telemetry.cppm` is the single telemetry module.
- Traces, metrics, and logs use the official `opentelemetry-cpp` API/global
  providers directly instead of custom implementations.
- Do not add custom providers, metric caches, trace-id generators, or span
  stacks.
- No stderr fallback logger. The application must register a logger first.
- If no logger is registered, messages are dropped; `FATAL` still aborts.

## Serde

- Compile-time descriptors and traits may stay static/consteval.
- Runtime services are instances with injected dependencies.
- Keep formatting metadata near its type and use `std::formatter` for enum/type
  string conversion.
