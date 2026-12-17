load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "shared",
    primary_interface = "shared.cppm",
    partitions = [
        "handler.cppm",
        "handler/types.cppm",
        "handler/template.cppm",
        "handler/interface.cppm",
        "handler/controller.cppm",
        "execution/pattern.cppm",
        "handler/base.cppm",
        "this/handler.cppm",
        "task/queue.cppm",
        "types.cppm",
        "byte/range_reader.cppm",
        "byte/range_writer.cppm",
        "byte/iterator_reader.cppm",
        "byte/iterator_writer.cppm",
        "flow.cppm",
        "flow/types.cppm",
        "flow/layer.cppm",
        "flow/base.cppm",
    ],
    deps = [
        "//include/io/buffering:io_buffering",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)
