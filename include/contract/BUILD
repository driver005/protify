load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "contract",
    primary_interface = "contract.cppm",
    partitions = [
        "consts.cppm",
        "contract/state.cppm",
        "worker.cppm",
        "types.cppm",
        "node.cppm",
        "signal/tree.cppm",
        "contract/handle.cppm",
        "auto/erase_contract.cppm",
        "auto/clear_execute_flag.cppm",
        "contract/group.cppm",
        "contract/thread_pool.cppm",
        "contract/registry.cppm",
    ],
    deps = [
        "//include/telemetry:telemetry",
        "//include/shared:shared",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)
