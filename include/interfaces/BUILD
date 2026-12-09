load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

# `interfaces` spans 2 dirs (interfaces/, io/), all partitions of one flat module.

congelado_module_library(
    name = "interfaces",
    primary_interface = "interfaces.cppm",
    partitions = [
        "client.cppm",
        "database.cppm",
        "consts.cppm",
        "logger.cppm",
        "otel.cppm",
        "protocol.cppm",
        "serde.cppm",
        "io/dispatch.cppm",
        "io/header.cppm",
        "io/io.cppm",
        "io/request.cppm",
        "io/response.cppm",
        "io/response_sink.cppm",
        "io/types.cppm",
    ],
    deps = [
        "//include/shared:shared",
        "//include/io/buffering:io_buffering",
        "//include/utils:utils_encode",
        "@reflect_cpp//:reflect-cpp",  # interfaces/serde.cppm: #include <rfl/Generic.hpp>
    ],
    visibility = ["//visibility:public"],
)
