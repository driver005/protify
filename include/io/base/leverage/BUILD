load("//third_party/toolchain:build_defs.bzl", "congelado_cc_test", "congelado_module_library")

# win32*.cppm excluded: base.cppm only re-exports win32 under #ifdef _WIN32, Linux-only for now.

congelado_module_library(
    name = "io_base_leverage",
    primary_interface = "base.cppm",
    partitions = [
        "op_type.cppm",
        "platform_types.cppm",
        "panic.cppm",
        "leverage.cppm",
        "posix_pending_op.cppm",
        "posix_context.cppm",
        "posix_leverager.cppm",
        "posix.cppm",
        "uring_api.cppm",
        "for_each_cqe.cppm",
        "uring.cppm",
        "types.cppm",
    ],
    deps = [
        "//include/shared:shared",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)

congelado_cc_test(
    name = "io_base_leverage_ring",
    srcs = ["ring_test.cc"],
    deps = [":io_base_leverage"],
)
