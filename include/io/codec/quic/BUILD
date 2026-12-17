load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "io_quic",
    primary_interface = "quic.cppm",
    partitions = [
        "connection.cppm",
        "ssl_error_formatter.cppm",
        "crypto_error.cppm",
        "crypto.cppm",
        "tls_context.cppm",
        "tls_session.cppm",
        "tls.cppm",
        "types_base.cppm",
        "quic_varint.cppm",
        "connection_id.cppm",
        "connection_state.cppm",
        "quic_stream.cppm",
        "byte_reader.cppm",
        "byte_writer.cppm",
        "types.cppm",
    ],
    deps = [
        "@openssl//:crypto",
    ],
    visibility = ["//visibility:public"],
)
