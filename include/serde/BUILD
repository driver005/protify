load(
    "//third_party/toolchain:build_defs.bzl",
    "congelado_cxx26_copts",
    "congelado_module_library",
)

congelado_module_library(
    name = "serde_types",
    primary_interface = "types/base.cppm",
    partitions = [
        "types/serde_format_entry.cppm",
        "types/value_kind.cppm",
        "types/value_kind_name.cppm",
        "types/value_kind_rules.cppm",
        "types/sql_column_desc.cppm",
        "types/sql_query_options.cppm",
        "types/sql_request.cppm",
        "types/app_error_kind.cppm",
        "types/app_error.cppm",
        "types/app_error_builder.cppm",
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
        "format/field_filter.cppm",
        "format/model_schema.cppm",
        "format/model_codec.cppm",
        "format/model_codec_vector.cppm",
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
