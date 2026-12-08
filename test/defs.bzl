"""Minimal sh_test wrapper for end-to-end tests under test/.

Bazel 9 removed native sh_test and this workspace does not depend on
rules_shell. This rule propagates runfiles, supports env vars, and runs the
script with bash. Exit code is the verdict.
"""

def _e2e_sh_test_impl(ctx):
    launcher = ctx.actions.declare_file(ctx.label.name + ".launcher.sh")
    env_lines = []
    for key, value in ctx.attr.env.items():
        env_lines.append("export {}={}".format(key, value))
    content = "\n".join(
        ["#!/usr/bin/env bash"] + env_lines + [
            "exec bash \"${{TEST_SRCDIR}}/${{TEST_WORKSPACE}}/{}\" \"$@\"".format(
                ctx.file.script.short_path,
            ),
        ],
    ) + "\n"
    ctx.actions.write(
        output = launcher,
        content = content,
        is_executable = True,
    )

    runfiles = ctx.runfiles(files = ctx.files.data + [ctx.file.script])
    for target in ctx.attr.data:
        default_runfiles = target[DefaultInfo].default_runfiles
        if default_runfiles != None:
            runfiles = runfiles.merge(default_runfiles)

    return [DefaultInfo(executable = launcher, runfiles = runfiles)]

e2e_sh_test = rule(
    implementation = _e2e_sh_test_impl,
    test = True,
    attrs = {
        "data": attr.label_list(allow_files = True),
        "script": attr.label(allow_single_file = True, mandatory = True),
        "env": attr.string_dict(),
    },
)
