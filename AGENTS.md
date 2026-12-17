# Code conventions

## Services and dependencies

- Do not hide runtime services behind static methods or file-local globals.
- Inject service instances explicitly; avoid nullable no-op reference wrappers.
- Do not add free helper bags or detail namespaces for runtime helpers.
- Do not use `friend class` to grant service access; expose a public constructor/API.
- Nested container `Iterator` / `IteratorBase` classes are allowed, including
  `friend class IteratorBase;` inside the owning container.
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

- Root `include/telemetry/registry.cppm` owns the one shared `Registry` for
  loggers, tracer providers, meter providers, and log-record providers.
- Do not split into separate Logger/Tracer/Meter/LogRecord registries.
- No stderr fallback logger. The application must register a logger first.
- If no logger is registered, messages are dropped; `FATAL` still aborts.
- Caches live in `include/telemetry/cache/`.
- Trace/span id generation lives in `include/telemetry/generator/ids.cppm`.
- Span types live in `include/telemetry/span/`.
- Do not create generic `types/` buckets for these domain types; use the
  domain folder (`cache/`, `generator/`, `span/`).

## Serde

- Compile-time descriptors and traits may stay static/consteval.
- Runtime services are instances with injected dependencies.
- Keep formatting metadata near its type and use `std::formatter` for enum/type
  string conversion.
