load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

congelado_module_library(
    name = "telemetry",
    primary_interface = "telemetry.cppm",
    deps = [
        "//include/interfaces:interfaces",
        "@io_opentelemetry_cpp//api",
    ],
    alwayslink = True,
    visibility = ["//visibility:public"],
)
