load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "shared",
    primary_interface = "shared.cppm",
    partitions = [
        "handler.cppm",
        "task_queue.cppm",
        "types.cppm",
        "flow.cppm",
    ],
    deps = [
        "//include/io/buffering:io_buffering",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)
