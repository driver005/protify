load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "pool",
    primary_interface = "base.cppm",
    partitions = [
        "deleter.cppm",
        "writer.cppm",
        "reader.cppm",
        "node.cppm",
        "slab_pool.cppm",
        "view.cppm",
        "session_counter.cppm",
        "session_counter_lease.cppm",
        "memory_budget.cppm",
        "virtual_arena.cppm",
        "buffer_block.cppm",
        "buffer_block_size_less.cppm",
        "buffer_block_address_less.cppm",
        "buffer_pool.cppm",
        "buffer_slice.cppm",
        "buffer_chain.cppm",
        "session_buffer_lease.cppm",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)
