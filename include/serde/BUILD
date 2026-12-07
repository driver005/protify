load("//bazel:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "serde",
    primary_interface = "serde.cppm",
    partitions = [
        "core.cppm",
        "json_codec.cppm",
        "converter.cppm",
        "cache.cppm",
        "error_kind.cppm",
        "error.cppm",
        "serializer.cppm",
    ],
    deps = [
        "//include/interfaces:interfaces",
        # io_layer_http2 is imported only under CONGELADO_TEST and would create a
        # serde -> http2 -> compressions -> error -> serde cycle here.
        "@reflect_cpp//:reflect-cpp",  # rfl.hpp / rfl/*.hpp
        "@simdjson//:simdjson",  # converter.cppm: simdjson.h
        "//third_party/tomlplusplus_shim:toml++",  # converter.cppm: toml++/toml.hpp
        "@stduuid//:stduuid",  # core.cppm / converter.cppm: uuid.h
    ],
    visibility = ["//visibility:public"],
)
