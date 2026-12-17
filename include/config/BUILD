load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "config",
    primary_interface = "base.cppm",
    partitions = [
        "plugin/config.cppm",
        "config/data.cppm",
        "json/plugin_field_parser.cppm",
        "loader.cppm",
    ],
    deps = [
        "@simdjson//:simdjson",  # loader.cppm: #include <simdjson.h>
        "//third_party/tomlplusplus_shim:toml++",  # loader.cppm: #include <toml++/toml.hpp> — see that target's comment
        "//include/telemetry:telemetry",  # loader.cppm: telemetry::TelemetryRef
    ],
    visibility = ["//visibility:public"],
)
