load(
    "//third_party/toolchain:build_defs.bzl",
    "congelado_cxx26_copts",
    "congelado_module_library",
)

congelado_module_library(
    name = "serde_types",
    primary_interface = "types/types.cppm",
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
        "error.cppm",
        "format/serde_facade.cppm",
        "store.cppm",
        "format/support.cppm",
        "format/support/field_value.cppm",
        "format/support/field_matches.cppm",
        "format/support/field_counts.cppm",
        "format/support/field_types.cppm",
        "format/support/has_validate.cppm",
        "format/support/field_filter.cppm",
        "format/support/is_present.cppm",
        "format/support/is_empty.cppm",
        "format/support/matches_pattern.cppm",
        "format/support/wire_key.cppm",
        "format/support/append_field.cppm",
        "format/support/append_fields.cppm",
        "format/support/validation_error.cppm",
        "format/support/empty_request_error.cppm",
        "format/support/invalid_json_error.cppm",
        "format/support/validate_field.cppm",
        "format/support/check_field.cppm",
        "format/support/validate_fields.cppm",
        "format/support/validate_model.cppm",
        "format/support/content_type_or_default.cppm",
        "format/support/as_bytes.cppm",
        "format/support/as_text.cppm",
        "format/support/decode_model.cppm",
        "format/serializer.cppm",
    ],
    copts = congelado_cxx26_copts() + ["-Iinclude/plugin/include"],
    deps = [
        "//include/interfaces:interfaces",
        "//include/plugin:plugin_abi",
        "//include/plugin:plugin_register",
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
