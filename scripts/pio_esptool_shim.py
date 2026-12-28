# PlatformIO post script, added to Bruce's extra_scripts by build.ps1 (PLATFORMIO_EXTRA_SCRIPTS).
#
# The espressif32 platform runs esptool through penv\Scripts\esptool.exe, a launcher generated
# by pip on this machine: local security policy blocks such .exe files ("Access is denied",
# even for reading), which breaks bootloader.bin / firmware.bin generation and the upload.
# esptool is installed as a module in the same penv: run it with `python -m esptool` instead.
import os

Import("env")  # noqa: F821 (SCons global)

tool = env.subst("$ERASETOOL").strip('"')  # noqa: F821
if os.name == "nt" and tool.lower().endswith("esptool.exe"):
    python = os.path.join(os.path.dirname(tool), "python.exe")
    if os.path.isfile(python):
        cmd = '"%s" -m esptool' % python
        env.Replace(OBJCOPY=cmd, ERASETOOL=cmd)  # noqa: F821
        # Upload (esptool protocol): UPLOADCMD = '$UPLOADER $UPLOADERFLAGS ...'.
        if env.subst("$UPLOADER").strip('"') == tool:  # noqa: F821
            env.Replace(UPLOADER=cmd)  # noqa: F821
        print("idfm: esptool run as '%s'" % cmd)
