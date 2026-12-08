load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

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
        "//include/telemetry:telemetry",
        "//include/io/buffering:io_buffering",
        "//include/io/types:io_types",
        "//include/io/extension/ping:io_extension_ping",
        "//include/interfaces:interfaces",
        "//include/contract:contract",
        "//include/error:error",
        "//include/config:config",
        "//include/router:router",
        "//include/io/base/engine:io_base_engine",
        "//include/io/base/leverage:io_base_leverage",
        "//include/utils/hashmap:hashmap",
        "//include/io/base/compressions:io_base_compressions",
        "//include/utils:utils_encode",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)
