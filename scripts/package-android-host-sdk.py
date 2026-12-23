#!/usr/bin/env python3
"""Package the Android mod host SDK (libsoh.so + android-host.json) from a
built Unboundr APK, so native mods can be compiled against the exact host
they will load into. Usage:
    package-android-host-sdk.py <apk> <source-commit> [output.zip]
"""
import hashlib
import json
import sys
import zipfile

def main() -> int:
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    apk_path, commit = sys.argv[1], sys.argv[2]
    output = sys.argv[3] if len(sys.argv) > 3 else "Unboundr-Android-ModSdk.zip"
    with zipfile.ZipFile(apk_path) as apk:
        library = apk.read("lib/arm64-v8a/libsoh.so")
    metadata = {
        "source_commit": commit,
        "abi": "arm64-v8a",
        "min_api": 24,
        "sha256": hashlib.sha256(library).hexdigest(),
    }
    with zipfile.ZipFile(output, "w", zipfile.ZIP_DEFLATED) as sdk:
        sdk.writestr("android-host.json", json.dumps(metadata) + "\n")
        sdk.writestr("libsoh.so", library)
    print(f"{output}: libsoh.so {len(library)} bytes, sha256 {metadata['sha256']}")
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
