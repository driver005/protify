load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "telemetry",
    primary_interface = "telemetry.cppm",
    partitions = [
        "registry.cppm",
        "facade.cppm",
        "otel/registry.cppm",
        "otel/telemetry.cppm",
    ],
    deps = [
        "//include/interfaces:interfaces",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)
