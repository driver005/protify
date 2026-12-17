load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "io_quic",
    primary_interface = "quic.cppm",
    partitions = [
        "connection.cppm",
        "ssl/error_formatter.cppm",
        "crypto/error.cppm",
        "crypto.cppm",
        "tls/context.cppm",
        "tls/session.cppm",
        "tls.cppm",
        "types/base.cppm",
        "quic/varint.cppm",
        "connection/id.cppm",
        "connection/state.cppm",
        "quic/stream.cppm",
        "byte/reader.cppm",
        "byte/writer.cppm",
        "types.cppm",
    ],
    deps = [
        "@openssl//:crypto",
    ],
    visibility = ["//visibility:public"],
)
