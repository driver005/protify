load("//third_party/toolchain:build_defs.bzl", "congelado_module_library")

# Independent single-file modules; subdirs (buffering/, reflect/, ...) have their own BUILD.

congelado_module_library(
    name = "utils_encode",
    primary_interface = "encode.cppm",
    visibility = ["//visibility:public"],
)

congelado_module_library(
    name = "utils_errno_translator",
    primary_interface = "errno_translator.cppm",
    visibility = ["//visibility:public"],
)
