load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "serde_core",
    primary_interface = "core.cppm",
    partitions = [
        "metadata.cppm",
        "field.cppm",
    ],
    deps = [
        "//include/interfaces:interfaces",
        "//include/serde:serde_types",
        "@reflect_cpp//:reflect-cpp",
        "@stduuid//:stduuid",
    ],
    visibility = ["//visibility:public"],
)
