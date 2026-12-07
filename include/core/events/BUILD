load("//bazel:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "core_events",
    primary_interface = "events.cppm",
    deps = [
        "//include/core/logger:core_logger",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)
