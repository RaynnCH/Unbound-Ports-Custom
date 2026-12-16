"""Fail closed on private metadata in an unsigned public Apple app bundle."""
import pathlib
import plistlib
import re
import subprocess
import sys
import json
import zipfile
import hashlib

app = pathlib.Path(sys.argv[1])
info = plistlib.loads((app / "Info.plist").read_bytes())
assert info["CFBundleDisplayName"] == "Unbound", "Nonstandard display name"
assert info["CFBundleName"] == "Unbound", "Nonstandard bundle name"
assert info["CFBundleIdentifier"] in {"com.linkzenic.unbound.ios", "com.linkzenic.unbound.tvos"}
assert info.get("SOHCloudKitProvisionedBuild") is False, "Public build must not claim personal provisioning"

private_keys = {
    "application-identifier", "com.apple.developer.team-identifier",
    "com.apple.developer.icloud-container-identifiers", "keychain-access-groups",
    "DevelopmentTeam", "TeamIdentifier", "ProvisioningProfile", "ProvisioningProfileUUID",
}
email = re.compile(r"[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+\.[A-Za-z]{2,}")
user_path = re.compile(r"(?:/Users/|/home/|[A-Za-z]:\\Users\\)")

def check_metadata(value):
    if isinstance(value, dict):
        for key, item in value.items():
            assert key not in private_keys and not key.startswith("TVOS"), "Private metadata key"
            check_metadata(item)
    elif isinstance(value, (list, tuple)):
        for item in value:
            check_metadata(item)
    elif isinstance(value, str):
        assert not email.search(value), "Email address in bundle metadata"
        assert not user_path.search(value), "Local user path in bundle metadata"

for path in app.rglob("*"):
    assert not path.is_symlink(), "Unexpected symlink in public app"
    assert path.name not in {
        "embedded.mobileprovision", "_CodeSignature", "BundledMods", "InitialData",
        "MacSettingsProfile.json", "Save", "shipofharkinian.json",
    }, "Private file in public app"
    assert path.suffix.lower() not in {".mobileprovision", ".p12", ".pfx", ".cer", ".key", ".entitlements"}, "Signing material in public app"
    if path.is_file() and path.suffix == ".plist":
        check_metadata(plistlib.loads(path.read_bytes()))

result = subprocess.run(["codesign", "-d", str(app)], capture_output=True)
assert result.returncode != 0 and b"not signed at all" in result.stderr, "Public app must have no code signature"
executable = app / info["CFBundleExecutable"]
strings = subprocess.check_output(["strings", str(executable)]).decode("utf-8", "replace")
assert not user_path.search(strings), "Local user path in executable"
print("PASS: standard identity; no provisioning, signing material, private bundle metadata, metadata emails, or local user paths.")

with zipfile.ZipFile(app / "Unbound-MissingLink-Support.o2r") as archive:
    porter = "missinglink/porter/layer.pack"
    assert archive.namelist() == ["manifest.json", porter], "Unexpected built-in support files"
    root = pathlib.Path(__file__).resolve().parents[1]
    with zipfile.ZipFile(root / "Android/native-support/missinglink.o2r") as reviewed:
        assert archive.read(porter) == reviewed.read(porter), "Unreviewed ML conversion data"
    manifest = json.loads(archive.read("manifest.json"))
    assert "binaries" not in manifest, "Built-in support contains a native package declaration"
    assert manifest["name"] == "missinglink" and manifest["quest"]["key"] == "missinglink"
assert (app / "dawndusk.recipe").read_bytes() == (root / "soh/romhacks/dawndusk.recipe").read_bytes()
print("PASS: expected quest declaration and conversion recipes.")

# Match the exact, previously approved Android data packs; never accept extra archives.
source_support = pathlib.Path(__file__).resolve().parents[1] / "soh/compatibility"
managed = app / "ManagedSupport"
assert (managed / ".bundled-mods/installed.tsv").read_bytes() == (source_support / ".bundled-mods/installed.tsv").read_bytes()
reviewed = json.loads((source_support / "provenance.json").read_text())["packs"]
allowed_archives = {"soh.o2r", "Unbound-MissingLink-Support.o2r"}
for pack in reviewed:
    relative = "ManagedSupport/mods/" + pack["name"] + ".o2r"
    payload = app / relative
    assert payload.stat().st_size == pack["bytes"]
    assert hashlib.sha256(payload.read_bytes()).hexdigest() == pack["sha256"], "Unreviewed managed pack"
    with zipfile.ZipFile(payload) as archive:
        assert not any(name.startswith("bin/") for name in archive.namelist()), "Native plugin in Apple support"
    allowed_archives.add(relative)
assert {str(path.relative_to(app)) for path in app.rglob("*.o2r")} == allowed_archives, "Unexpected archive in Apple app"
print("PASS: exact approved managed data packs; no native plugins or downloaded texture supplement.")
