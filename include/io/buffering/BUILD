load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "io_buffering",
    primary_interface = "base.cppm",
    partitions = [
        "deleter.cppm",
        "writer.cppm",
        "reader.cppm",
        "node.cppm",
        "slab_pool.cppm",
        "view.cppm",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)
