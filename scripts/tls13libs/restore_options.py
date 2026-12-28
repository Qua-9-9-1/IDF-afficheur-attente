"""Restores the options of the prebuilt Arduino components after the TLS 1.3 rebuild.

Run by build.ps1 after the tls13libs project: restore_options.py <libs>/<mcu> <memory_type>

The platform's HybridCompile only knows the ESP-IDF components: the options of the components
added by the Arduino library builder (Arduino TinyUSB, camera, Matter, ...) vanish from the new
sdkconfig / sdkconfig.h, which breaks Bruce (USBMSC undefined). Their libraries are still the
prebuilt ones, compiled with the original options: those are restored from sdkconfig.orig.
Options known to the rebuild (set, or explicitly disabled such as the SPIRAM mode of another
memory type) are kept as rebuilt.

Writes <libs>/<mcu>/idfm_tls13.stamp when done (checked by build.ps1). Idempotent.
"""
import os
import re
import sys

STAMP = "idfm_tls13.stamp"
MARKER = "idfm_mbedtls.copied"  # written by fix_libs.py
HEADER_TAG = "/* idfm: options of the prebuilt Arduino components, restored from sdkconfig.orig */"
CONFIG_TAG = "# idfm: options of the prebuilt Arduino components, restored from sdkconfig.orig"


def parse_sdkconfig(path):
    """Set options (name -> value) and names explicitly disabled ("# CONFIG_X is not set")."""
    opts, unset = {}, set()
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            m = re.match(r"^(CONFIG_[A-Za-z0-9_]+)=(.*)$", line)
            if m:
                opts[m.group(1)] = m.group(2)
            m = re.match(r"^# (CONFIG_[A-Za-z0-9_]+) is not set$", line)
            if m:
                unset.add(m.group(1))
    return opts, unset


def main(chip_dir, mem_type):
    orig = os.path.join(chip_dir, "sdkconfig.orig")
    new = os.path.join(chip_dir, "sdkconfig")
    header = os.path.join(chip_dir, mem_type, "include", "sdkconfig.h")
    for path in (orig, new, header, os.path.join(chip_dir, MARKER)):
        if not os.path.isfile(path):
            print("idfm: ERROR %s not found" % path)
            return 1

    original, _ = parse_sdkconfig(orig)
    current, current_unset = parse_sdkconfig(new)
    with open(header, encoding="utf-8") as f:
        header_text = f.read()
    defined = set(re.findall(r"^#define (CONFIG_[A-Za-z0-9_]+)", header_text, re.M))

    missing = [(k, v) for k, v in original.items() if k not in current and k not in current_unset]
    if missing:
        with open(new, "a", encoding="utf-8") as f:
            f.write("\n%s\n" % CONFIG_TAG)
            f.writelines("%s=%s\n" % (k, v) for k, v in missing)
    to_define = [(k, v) for k, v in original.items()
                 if k not in defined and k not in current_unset and k not in current]
    if to_define:
        with open(header, "a", encoding="utf-8") as f:
            f.write("\n%s\n" % HEADER_TAG)
            for k, v in to_define:
                f.write("#define %s %s\n" % (k, "1" if v == "y" else v))
    print("idfm: restored %d options (sdkconfig), %d defines (sdkconfig.h)" % (len(missing), len(to_define)))

    with open(os.path.join(chip_dir, STAMP), "w") as f:
        f.write("TLS 1.3 libraries installed (fix_libs.py + restore_options.py)\n")
    return 0


if __name__ == "__main__":
    if len(sys.argv) != 3:
        print(__doc__)
        sys.exit(2)
    sys.exit(main(sys.argv[1], sys.argv[2]))
