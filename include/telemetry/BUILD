load("//bazel:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "telemetry",
    primary_interface = "telemetry.cppm",
    partitions = [
        "registry.cppm",
        "facade.cppm",
        "otel/registry.cppm",
        "otel/span.cppm",
        "otel/metrics.cppm",
        "otel/http.cppm",
        "otel/publish.cppm",
        "otel/telemetry.cppm",
    ],
    deps = [
        "//include/interfaces:interfaces",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)
