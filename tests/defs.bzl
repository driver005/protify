"""Minimal `sh_test` for this package.

Bazel 9 removed the native `sh_*` rules and the main module does not
`bazel_dep` on `@rules_shell`, so loading `@rules_shell//shell:sh_test.bzl`
fails with "No repository visible as '@rules_shell'". Adding that dependency
means editing MODULE.bazel, which this package does not own. This rule is the
smallest equivalent: wrap the script in a launcher, propagate runfiles, run it
as a test (exit code is the verdict).
"""

def _http2_sh_test_impl(ctx):
    launcher = ctx.actions.declare_file(ctx.label.name + ".launcher.sh")
    ctx.actions.write(
        output = launcher,
        content = "#!/usr/bin/env bash\nexec bash \"${{TEST_SRCDIR}}/${{TEST_WORKSPACE}}/{}\" \"$@\"\n".format(
            ctx.file.script.short_path,
        ),
        is_executable = True,
    )

    runfiles = ctx.runfiles(files = ctx.files.data + [ctx.file.script])
    for target in ctx.attr.data:
        default_runfiles = target[DefaultInfo].default_runfiles
        if default_runfiles != None:
            runfiles = runfiles.merge(default_runfiles)

    return [DefaultInfo(executable = launcher, runfiles = runfiles)]

http2_sh_test = rule(
    implementation = _http2_sh_test_impl,
    test = True,
    attrs = {
        "data": attr.label_list(allow_files = True),
        "script": attr.label(allow_single_file = True, mandatory = True),
    },
)
