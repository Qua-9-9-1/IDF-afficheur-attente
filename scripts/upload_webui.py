"""Uploads the app's data files (sd/idfm) to the device's internal LittleFS through Bruce's WebUI.

Without an SD card, the app reads /idfm/* from LittleFS. Start the WebUI on the device first
(Bruce: Files > WebUI, Wi-Fi on the same network as the PC), then:

    .tools\\python\\tools\\python.exe scripts\\upload_webui.py 192.168.1.42
    ... --bus          also the bus stop files (sd/idfm/bus, ~1900 files, several minutes)
    ... --config       also config.json (API key; skipped by default)

Standard library only. Uses the WebUI endpoints: POST /login, GET /listfiles (selects the
filesystem and target folder), POST /upload (multipart, sub-folders created by the device).
"""

import argparse
import http.cookiejar
import sys
import time
import urllib.parse
import urllib.request
import uuid
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "sd" / "idfm"


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("host", help="device IP shown by the WebUI screen")
    ap.add_argument("--user", default="admin")
    ap.add_argument("--password", default="bruce")
    ap.add_argument("--bus", action="store_true", help="also upload sd/idfm/bus/*")
    ap.add_argument("--config", action="store_true", help="also upload config.json")
    args = ap.parse_args()

    base = f"http://{args.host}"
    jar = http.cookiejar.CookieJar()
    opener = urllib.request.build_opener(urllib.request.HTTPCookieProcessor(jar))

    form = urllib.parse.urlencode({"username": args.user, "password": args.password}).encode()
    opener.open(urllib.request.Request(base + "/login", data=form), timeout=15).read()
    if not any(c.name == "BRUCESESSION" for c in jar):
        print("Login failed (user/password?)", file=sys.stderr)
        return 1

    files = sorted(p for p in SRC.glob("*.json") if p.name != "config.example.json")
    if not args.config:
        files = [p for p in files if p.name != "config.json"]
    if args.bus:
        files += sorted((SRC / "bus").glob("*.json"))
    if not files:
        print(f"Nothing to upload in {SRC}", file=sys.stderr)
        return 1

    # Selects LittleFS and the /idfm folder as the upload target (server-side state).
    opener.open(f"{base}/listfiles?fs=LittleFS&folder=/idfm", timeout=15).read()

    start = time.time()
    for i, path in enumerate(files, 1):
        name = path.relative_to(SRC).as_posix()  # "bus/stops_X.json": folder created on the device
        boundary = uuid.uuid4().hex
        body = (
            f"--{boundary}\r\nContent-Disposition: form-data; name=\"file\"; filename=\"{name}\"\r\n"
            "Content-Type: application/octet-stream\r\n\r\n"
        ).encode() + path.read_bytes() + f"\r\n--{boundary}--\r\n".encode()
        req = urllib.request.Request(base + "/upload", data=body)
        req.add_header("Content-Type", f"multipart/form-data; boundary={boundary}")
        for attempt in range(3):
            try:
                opener.open(req, timeout=30).read()
                break
            except OSError as e:
                if attempt == 2:
                    print(f"\nFailed: {name}: {e}", file=sys.stderr)
                    return 1
                time.sleep(1)
        print(f"\r[{i}/{len(files)}] {name:<40}", end="", flush=True)
    print(f"\nDone: {len(files)} files to LittleFS:/idfm in {time.time() - start:.0f} s")
    return 0


if __name__ == "__main__":
    sys.exit(main())
