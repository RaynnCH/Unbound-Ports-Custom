"""Package the exact public ARM64 host from an APK; never include game/user assets."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import zipfile

HOST = "lib/arm64-v8a/libsoh.so"
MEMBERS = {"android-host.json", "libsoh.so"}


def require(condition, message):
    if not condition:
        raise ValueError(message)


def validate_library(data):
    require(len(data) >= 64 and data[:6] == b"\x7fELF\x02\x01", "Expected a little-endian ELF64 host")
    require(struct.unpack_from("<HH", data, 16) == (3, 183), "Expected an Android ARM64 shared library")


def apk_library(apk):
    with zipfile.ZipFile(apk) as archive:
        entries = [i for i in archive.infolist() if i.filename == HOST]
        require(len(entries) == 1 and entries[0].file_size <= 128 * 1024 * 1024,
                "Expected one bounded ARM64 libsoh.so in the APK")
        data = archive.read(entries[0])
    validate_library(data)
    return data


def verify(sdk, commit, apk=None):
    require(re.fullmatch(r"[0-9a-f]{40}", commit or ""), "Expected an exact public source commit")
    with zipfile.ZipFile(sdk) as archive:
        require(len(archive.infolist()) == 2 and set(archive.namelist()) == MEMBERS,
                "SDK must contain only android-host.json and libsoh.so")
        require(all(i.file_size <= 128 * 1024 * 1024 for i in archive.infolist()), "SDK member too large")
        metadata = json.loads(archive.read("android-host.json"))
        data = archive.read("libsoh.so")
    validate_library(data)
    require(isinstance(metadata, dict) and metadata.get("source_commit") == commit,
            "SDK source commit does not match the Android build")
    require(metadata.get("abi") == "arm64-v8a" and metadata.get("min_api") == 24,
            "SDK ABI or API level mismatch")
    require(metadata.get("sha256") == hashlib.sha256(data).hexdigest(), "SDK library digest mismatch")
    if apk is not None:
        require(data == apk_library(apk), "SDK host differs from the released APK")
    return metadata


def create(apk, output, commit):
    require(re.fullmatch(r"[0-9a-f]{40}", commit or ""), "Expected an exact public source commit")
    data = apk_library(apk)
    metadata = {"source_commit": commit, "abi": "arm64-v8a", "min_api": 24,
                "sha256": hashlib.sha256(data).hexdigest()}
    output = Path(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(output, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as archive:
        for name, contents in (("android-host.json", (json.dumps(metadata, sort_keys=True) + "\n").encode()),
                               ("libsoh.so", data)):
            info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.external_attr = 0o100644 << 16
            archive.writestr(info, contents, compresslevel=9)
    verify(output, commit, apk)
    return output


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("apk", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--commit", required=True)
    parser.add_argument("--verify", action="store_true")
    args = parser.parse_args()
    if args.verify:
        verify(args.output, args.commit, args.apk)
    else:
        create(args.apk, args.output, args.commit)
    print("Android host SDK verified against the exact APK and source commit")


if __name__ == "__main__":
    main()
