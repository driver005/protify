load("//bazel:build_defs.bzl", "congelado_module_library")

# helper.cppm is a real partition, imported by stream.cppm but never re-exported by http2.cppm.

congelado_module_library(
    name = "io_layer_http2",
    primary_interface = "http2.cppm",
    partitions = [
        "consts.cppm",
        "executor.cppm",
        "extension.cppm",
        "flow.cppm",
        "frame.cppm",
        "handshake.cppm",
        "helper.cppm",
        "plugin.cppm",
        "req.cppm",
        "res.cppm",
        "session.cppm",
        "settings.cppm",
        "stream.cppm",
    ],
    deps = [
        "//include/shared:shared",
        "//include/core/logger:core_logger",
        "//io/buffering:io_buffering",
        "//io/types:io_types",
        "//io/extension/ping:io_extension_ping",
        "//include/interfaces:interfaces",
        "//include/core/events:core_events",
        "//include/core/contracts:core_contract",
        "//include/core/error:core_error",
        "//include/core/config:core_config",
        "//router:core_router",
        "//io/base/engine:io_base_engine",
        "//io/base/leverage:io_base_leverage",
        "//include/utils/hashmap:hashmap",
        "//io/base/compressions:io_base_compressions",
        "//include/utils:utils_encode",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)
