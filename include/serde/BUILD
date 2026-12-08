load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "serde",
    primary_interface = "serde.cppm",
    partitions = [
        "error_kind.cppm",
        "error.cppm",
        "format/serializer.cppm",
        "cache/cache.cppm",
    ],
    deps = [
        "//include/interfaces:interfaces",
        "//include/serde/core:serde_core",
        "//plugin/serde_model:serde_model",
        "//plugin/serde_host:serde_host",
        "@reflect_cpp//:reflect-cpp",  # rfl.hpp / rfl/*.hpp
        "@simdjson//:simdjson",  # format/converters.cppm: simdjson.h
        "//third_party/tomlplusplus_shim:toml++",  # format/converters.cppm: toml++/toml.hpp
        "@stduuid//:stduuid",  # core/field.cppm / format/field_converter.cppm: uuid.h
    ],
    visibility = ["//visibility:public"],
)
