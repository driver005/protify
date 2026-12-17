load("//third_party/toolchain:build_defs.bzl", "congelado_cc_binary", "congelado_module_library")
load("//test:defs.bzl", "e2e_sh_test")

# Standalone SDK for the HTTP/2 stack: route builder, server lifecycle, and async client.
congelado_module_library(
    name = "protify",
    primary_interface = "sdk.cppm",
    partitions = [
        "types.cppm",
        "aliases.cppm",
        "status_info.cppm",
        "response_data.cppm",
        "response_callback.cppm",
        "server_options.cppm",
        "client_options.cppm",
        "request.cppm",
        "response.cppm",
        "route_builder.cppm",
        "server.cppm",
        "client.cppm",
    ],
    deps = [
        "//include/contract:contract",
        "//include/interfaces:interfaces",
        "//include/shared:shared",
        "//include/telemetry:telemetry",
        "//include/io/base/engine:io_base_engine",
        "//include/io/base/leverage:io_base_leverage",
        "//include/io/buffering:io_buffering",
        "//include/io/layer/http2:io_layer_http2",
        "//include/router:router",
    ],
    visibility = ["//visibility:public"],
)

congelado_cc_binary(
    name = "hello_server",
    srcs = ["hello_server.cc"],
    deps = [
        ":protify",
        "@openssl//:crypto",
        "@openssl//:ssl",
        "@system_libstdcxx//:std",
    ],
    visibility = ["//visibility:public"],
)

congelado_cc_binary(
    name = "health_client",
    srcs = ["health_client.cc"],
    deps = [
        ":protify",
        "@openssl//:crypto",
        "@openssl//:ssl",
        "@system_libstdcxx//:std",
    ],
    visibility = ["//visibility:public"],
)

e2e_sh_test(
    name = "sdk_e2e",
    size = "small",
    timeout = "moderate",
    script = "sdk_e2e.sh",
    data = [
        ":health_client",
        ":hello_server",
    ],
    tags = [
        "e2e",
        "sdk",
    ],
)
