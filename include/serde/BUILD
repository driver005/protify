load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "serde",
    primary_interface = "serde.cppm",
    partitions = [
        "core/core.cppm",
        "core/metadata.cppm",
        "core/field.cppm",
        "core/error_kind.cppm",
        "core/error.cppm",
        "format/json_codec.cppm",
        "format/converter.cppm",
        "format/field_converter.cppm",
        "format/named_tuple.cppm",
        "format/field_converter_serializable.cppm",
        "format/converters.cppm",
        "format/serializer.cppm",
        "cache/cache.cppm",
    ],
    deps = [
        "//include/interfaces:interfaces",
        "@reflect_cpp//:reflect-cpp",  # rfl.hpp / rfl/*.hpp
        "@simdjson//:simdjson",  # format/converters.cppm: simdjson.h
        "//third_party/tomlplusplus_shim:toml++",  # format/converters.cppm: toml++/toml.hpp
        "@stduuid//:stduuid",  # core/field.cppm / format/field_converter.cppm: uuid.h
    ],
    visibility = ["//visibility:public"],
)
