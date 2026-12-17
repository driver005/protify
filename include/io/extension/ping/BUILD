load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "io_extension_ping",
    primary_interface = "ping.cppm",
    partitions = [
        "rtt_stats.cppm",
        "action_kind.cppm",
        "action.cppm",
        "config.cppm",
        "ping_tracker.cppm",
    ],
    visibility = ["//visibility:public"],
)
