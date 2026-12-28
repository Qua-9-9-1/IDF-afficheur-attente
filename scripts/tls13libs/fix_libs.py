# PlatformIO post script of the tls13libs project (copied next to its platformio.ini by build.ps1).
#
# The platform's HybridCompile (custom_sdkconfig) installs the rebuilt ESP-IDF libraries into
# framework-arduinoespressif32-libs, but only the .a files found one level below
# build/esp-idf/<component>/. The actual mbedTLS libraries live deeper (esp-idf/mbedtls/mbedtls/
# library, 3rdparty/...) and would stay at their prebuilt version, without TLS 1.3. They are
# copied here, just before the platform deletes the build folder. The TLS library is named
# libmbedtls_2.a in the Arduino package (libmbedtls.a is the small ESP-IDF wrapper component).
#
# The options of the prebuilt Arduino components are restored afterwards by restore_options.py.
import os
import shutil

Import("env")  # noqa: F821 (SCons global)

NESTED_LIBS = {
    ("mbedtls", "mbedtls", "library", "libmbedtls.a"): "libmbedtls_2.a",
    ("mbedtls", "mbedtls", "library", "libmbedcrypto.a"): "libmbedcrypto.a",
    ("mbedtls", "mbedtls", "library", "libmbedx509.a"): "libmbedx509.a",
    ("mbedtls", "mbedtls", "3rdparty", "p256-m", "libp256m.a"): "libp256m.a",
    ("mbedtls", "mbedtls", "3rdparty", "everest", "libeverest.a"): "libeverest.a",
}
MARKER = "idfm_mbedtls.copied"

platform = env.PioPlatform()  # noqa: F821
mcu = env.BoardConfig().get("build.mcu", "esp32s3")  # noqa: F821
chip_dir = os.path.join(platform.get_package_dir("framework-arduinoespressif32-libs"), mcu)
build_idf = os.path.join(env.subst("$PROJECT_BUILD_DIR"), env.subst("$PIOENV"), "esp-idf")  # noqa: F821


def copy_nested_libs(target, source, env):
    if not os.path.isdir(os.path.join(build_idf, "mbedtls", "mbedtls", "library")):
        return None  # not the HybridCompile pass
    lib_dst = os.path.join(chip_dir, "lib")
    for parts, name in NESTED_LIBS.items():
        src = os.path.join(build_idf, *parts)
        if not os.path.isfile(src):
            print("idfm: ERROR missing rebuilt library %s" % src)
            return 1
        shutil.copyfile(src, os.path.join(lib_dst, name))
        print("idfm: installed rebuilt %s" % name)
    with open(os.path.join(chip_dir, MARKER), "w") as f:
        f.write("mbedTLS libraries installed by scripts/tls13libs/fix_libs.py\n")
    return None


# The platform installs the libraries in a post action of checkprogsize, then deletes the build
# folder: copy the nested libraries just before.
env.AddPreAction("checkprogsize", env.Action(copy_nested_libs, "idfm: installing rebuilt mbedTLS"))  # noqa: F821
