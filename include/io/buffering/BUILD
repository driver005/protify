load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "io_buffering",
    primary_interface = "base.cppm",
    partitions = [
        "deleter/internal.cppm",
        "deleter/concrete.cppm",
        "deleter.cppm",
        "writer.cppm",
        "node/reader.cppm",
        "advance/reader.cppm",
        "reader.cppm",
        "node/pool.cppm",
        "node.cppm",
        "slab/pool.cppm",
        "node/view.cppm",
        "view.cppm",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)
