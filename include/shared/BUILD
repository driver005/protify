load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "shared",
    primary_interface = "shared.cppm",
    partitions = [
        "handler.cppm",
        "handler_types.cppm",
        "handler_template.cppm",
        "handler_interface.cppm",
        "handler_controller.cppm",
        "execution_pattern.cppm",
        "handler_base.cppm",
        "this_handler.cppm",
        "task_queue.cppm",
        "types.cppm",
        "byte_range_reader.cppm",
        "byte_range_writer.cppm",
        "byte_iterator_reader.cppm",
        "byte_iterator_writer.cppm",
        "flow.cppm",
        "flow_types.cppm",
        "flow_layer.cppm",
        "flow_base.cppm",
    ],
    deps = [
        "//include/io/buffering:io_buffering",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)
