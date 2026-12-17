load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "contract",
    primary_interface = "contract.cppm",
    partitions = [
        "consts.cppm",
        "contract_state.cppm",
        "worker.cppm",
        "types.cppm",
        "node.cppm",
        "signal_tree.cppm",
        "contract_handle.cppm",
        "auto_erase_contract.cppm",
        "auto_clear_execute_flag.cppm",
        "contract_group.cppm",
        "contract_thread_pool.cppm",
        "contract_registry.cppm",
    ],
    deps = [
        "//include/telemetry:telemetry",
        "//include/shared:shared",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)
