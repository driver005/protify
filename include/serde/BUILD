load(
    "//third_party/toolchain:build_defs.bzl",
    "congelado_cxx26_copts",
    "congelado_module_library",
)

congelado_module_library(
    name = "serde_types",
    primary_interface = "types/base.cppm",
    partitions = [
        "types/serde/format_entry.cppm",
        "types/value/kind.cppm",
        "types/value/kind_name.cppm",
        "types/value/kind_rules.cppm",
        "types/sql/column_desc.cppm",
        "types/sql/query_options.cppm",
        "types/sql/request.cppm",
        "types/app/error_kind.cppm",
        "types/app/error.cppm",
        "types/app/error_builder.cppm",
    ],
    deps = [
        "//include/interfaces:interfaces",
        "@stduuid//:stduuid",
    ],
    visibility = ["//visibility:public"],
)

congelado_module_library(
    name = "serde_runtime",
    primary_interface = "runtime.cppm",
    deps = [
        ":serde_types",
        "//include/interfaces:interfaces",
    ],
    visibility = ["//visibility:public"],
)

congelado_module_library(
    name = "serde",
    primary_interface = "serde.cppm",
    partitions = [
        "error/base.cppm",
        "error/responder.cppm",
        "error/serializable.cppm",
        "format/facade.cppm",
        "format/field/filter.cppm",
        "format/model/schema.cppm",
        "format/model/codec.cppm",
        "format/model/codec_vector.cppm",
        "format/support.cppm",
        "format/support/definitions.cppm",
        "format/serializer.cppm",
        "store/base.cppm",
        "store/query.cppm",
        "store/store.cppm",
        "store/render.cppm",
    ],
    copts = congelado_cxx26_copts(),
    deps = [
        "//include/interfaces:interfaces",
        ":serde_runtime",
        ":serde_types",
        "//include/serde/core:serde_core",
        "//plugin/serde_model:serde_model",
        "@reflect_cpp//:reflect-cpp",  # rfl.hpp / rfl/*.hpp
        "@simdjson//:simdjson",  # format/converters.cppm: simdjson.h
        "//third_party/tomlplusplus_shim:toml++",  # format/converters.cppm: toml++/toml.hpp
        "@stduuid//:stduuid",  # core/field.cppm / format/field_converter.cppm: uuid.h
    ],
    visibility = ["//visibility:public"],
)
