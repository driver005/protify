load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "contract",
    primary_interface = "contract.cppm",
    partitions = [
        "consts.cppm",
        "signal_tree.cppm",
        "types.cppm",
    ],
    deps = [
        "//include/telemetry:telemetry",
        "//include/shared:shared",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)
