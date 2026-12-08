load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

# types.cppm's real partition is `:utils`, not `:types` — filename doesn't match.

congelado_module_library(
    name = "router",
    primary_interface = "base.cppm",
    partitions = [
        "router.cppm",
        "builder.cppm",
        "handler.cppm",
        "middleware.cppm",
        "types.cppm",
        "node.cppm",
        "tree.cppm",
        "executor.cppm",
        "consts.cppm",
        "route_config.cppm",
        "redirect.cppm",
    ],
    deps = [
        "//include/interfaces:interfaces",
        "//include/telemetry:telemetry",
        "//include/shared:shared",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)
