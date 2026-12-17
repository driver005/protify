load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "telemetry",
    primary_interface = "telemetry.cppm",
    partitions = [
        "registry.cppm",
        "fallback_logger.cppm",
        "span_stack.cppm",
        "id_generator.cppm",
        "scoped_span.cppm",
        "facade.cppm",
        "otel/tracer_registry.cppm",
        "otel/meter_registry.cppm",
        "otel/log_record_registry.cppm",
        "otel/telemetry.cppm",
    ],
    deps = [
        "//include/interfaces:interfaces",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)
