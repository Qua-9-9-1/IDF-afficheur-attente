# PlatformIO post script, added to extra_scripts by build.ps1 (PLATFORMIO_EXTRA_SCRIPTS).
#
# On Windows, SCons runs every command through `cmd /C`, limited to 8191 characters. The
# ESP-IDF linker script generation (ldgen, HybridCompile of the TLS 1.3 libraries) passes all
# linker fragments with full paths and goes over it: "The command line is too long".
# Commands above that limit are started directly (CreateProcess, 32767 characters) instead.
import os
import subprocess

Import("env")  # noqa: F821 (SCons global)

CMD_EXE_LIMIT = 8000

if os.name == "nt":
    _spawn = env["SPAWN"]  # noqa: F821

    def _long_cmd_spawn(sh, escape, cmd, args, spawn_env):
        line = " ".join(args)
        if len(line) <= CMD_EXE_LIMIT:
            return _spawn(sh, escape, cmd, args, spawn_env)
        child_env = {str(k): str(v) for k, v in spawn_env.items()}
        try:
            return subprocess.call(line, env=child_env)
        except OSError as e:
            print("idfm: failed to run a long command (%d chars): %s" % (len(line), e))
            return 1

    env.Replace(SPAWN=_long_cmd_spawn)  # noqa: F821
