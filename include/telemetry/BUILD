load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "cache",
    primary_interface = "cache/base.cppm",
    partitions = [
        "cache/counter.cppm",
        "cache/histogram.cppm",
    ],
    deps = [
        "//include/interfaces:interfaces",
    ],
    visibility = ["//visibility:public"],
)

congelado_module_library(
    name = "generator",
    primary_interface = "generator/base.cppm",
    partitions = [
        "generator/ids.cppm",
    ],
    visibility = ["//visibility:public"],
)

congelado_module_library(
    name = "span",
    primary_interface = "span/base.cppm",
    partitions = [
        "span/scoped.cppm",
        "span/stack.cppm",
        "span/new.cppm",
    ],
    deps = [
        "//include/interfaces:interfaces",
    ],
    visibility = ["//visibility:public"],
)

congelado_module_library(
    name = "telemetry",
    primary_interface = "telemetry.cppm",
    partitions = [
        "registry.cppm",
        "otel/base.cppm",
        "otel/telemetry.cppm",
        "ref.cppm",
    ],
    deps = [
        ":cache",
        ":generator",
        ":span",
        "//include/interfaces:interfaces",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)
