load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "io_buffering",
    primary_interface = "base.cppm",
    partitions = [
        "deleter_internal.cppm",
        "deleter_concrete.cppm",
        "deleter.cppm",
        "writer.cppm",
        "node_reader.cppm",
        "advance_reader_adaptor.cppm",
        "reader.cppm",
        "node_pool.cppm",
        "node.cppm",
        "slab_pool.cppm",
        "node_view.cppm",
        "view.cppm",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)
