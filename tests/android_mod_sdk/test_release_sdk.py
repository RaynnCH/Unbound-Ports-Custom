"""APK-derived SDK contents and release-pipeline checks; no game files or network."""
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import struct
import sys
import tempfile
import unittest
from unittest.mock import patch
import zipfile

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
import android_mod_sdk as sdk
spec = importlib.util.spec_from_file_location("publish_mobile", ROOT / "scripts/publish-mobile.py")
publisher = importlib.util.module_from_spec(spec)
spec.loader.exec_module(publisher)
COMMIT = "a" * 40


def library(marker=0):
    data = bytearray(64)
    data[:6] = b"\x7fELF\x02\x01"
    struct.pack_into("<HH", data, 16, 3, 183)
    data[63] = marker
    return bytes(data)


def apk(path, payload=None):
    with zipfile.ZipFile(path, "w") as z:
        z.writestr(sdk.HOST, payload if payload is not None else library())
        z.writestr("assets/private.sav", "must not enter the SDK")
        z.writestr("assets/game.z64", "must not enter the SDK")
        z.writestr("assets/graphics.o2r", "must not enter the SDK")
    return path


class SdkTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.apk = apk(self.root / "app.apk")

    def test_exact_library_only_and_deterministic_archive(self):
        a = sdk.create(self.apk, self.root / "a.zip", COMMIT)
        b = sdk.create(self.apk, self.root / "b.zip", COMMIT)
        self.assertEqual(a.read_bytes(), b.read_bytes())
        with zipfile.ZipFile(a) as z:
            self.assertEqual(set(z.namelist()), sdk.MEMBERS)
            self.assertEqual(z.read("libsoh.so"), library())
        self.assertEqual(sdk.verify(a, COMMIT, self.apk)["source_commit"], COMMIT)

    def test_wrong_commit_host_and_abi_rejected(self):
        a = sdk.create(self.apk, self.root / "a.zip", COMMIT)
        with self.assertRaises(ValueError): sdk.verify(a, "b" * 40, self.apk)
        other = apk(self.root / "other.apk", library(1))
        with self.assertRaises(ValueError): sdk.verify(a, COMMIT, other)
        bad = bytearray(library());struct.pack_into("<H", bad, 18, 62)
        with self.assertRaises(ValueError): sdk.create(apk(self.root / "bad.apk", bad), self.root / "bad.zip", COMMIT)
        with self.assertRaises(ValueError): sdk.create(self.apk, self.root / "bad.zip", "main")

    def test_extra_and_duplicate_sdk_members_rejected(self):
        a = sdk.create(self.apk, self.root / "a.zip", COMMIT)
        with zipfile.ZipFile(a, "a") as z: z.writestr("../extra", "no")
        with self.assertRaises(ValueError): sdk.verify(a, COMMIT)
        duplicate = self.root / "duplicate.apk"
        with zipfile.ZipFile(duplicate, "w") as z:
            z.writestr(sdk.HOST, library());z.writestr(sdk.HOST, library())
        with self.assertRaises(ValueError): sdk.create(duplicate, self.root / "bad.zip", COMMIT)

    def test_tampered_manifest_rejected(self):
        a = self.root / "a.zip"
        with zipfile.ZipFile(a, "w") as z:
            z.writestr("libsoh.so", library())
            z.writestr("android-host.json", json.dumps({"source_commit":COMMIT,"abi":"arm64-v8a","min_api":24,"sha256":"0"*64}))
        with self.assertRaises(ValueError): sdk.verify(a, COMMIT)


class ReleaseTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        old = Path.cwd();os.chdir(self.root);self.addCleanup(os.chdir, old)
        (self.root / "candidate").mkdir()
        (self.root / "candidate/port-version.json").write_text('{"version":"1.2.3","channel":"beta.7"}')
        self.env = patch.dict(os.environ, {"RELEASE_TAG":"v1.2.3-beta.7","RELEASE_COMMIT":COMMIT,
            "BUILD_RUN":"123","RUNNER_TEMP":str(self.root),"RELEASE_NOTES":"Approved fixture notes",
            "PRIVATE_VALUES":'{"fixture":"not-present-in-fixtures"}'})
        self.env.start();self.addCleanup(self.env.stop)
        self.built_sdk = False;self.bad_sdk = False
        self.seen_sdk_scan = False

    def run_command(self, cmd, **kwargs):
        if cmd[:3] == ["gh", "run", "download"]:
            name = cmd[cmd.index("-n")+1];folder = Path(cmd[cmd.index("-D")+1]);folder.mkdir(parents=True)
            ext = "apk" if name == "Unbound-Android" else "ipa"
            target = folder / (name+"."+ext)
            if ext == "apk": apk(target)
            else: target.write_bytes(b"public fixture")
            (folder / (target.name+".sha256")).write_text(hashlib.sha256(target.read_bytes()).hexdigest()+"  "+target.name+"\n")
            (folder / ("privacy-android.json" if ext=="apk" else "privacy-"+name.split("-")[1]+".json")).write_text('{"passed":true}')
            if ext=="apk" and self.built_sdk:
                package=sdk.create(target,folder/"Unbound-Android-ModSdk.zip","b"*40 if self.bad_sdk else COMMIT)
                (folder/(package.name+".sha256")).write_text(hashlib.sha256(package.read_bytes()).hexdigest()+"  "+package.name+"\n")
                (folder/"privacy-android-sdk.json").write_text('{"passed":true}')
        elif "verify-release-privacy.py" in str(cmd[1]):
            self.seen_sdk_scan = any(x.name.endswith("Android-ModSdk.zip") for x in publisher.FILES.iterdir())
        else: self.fail("Unexpected external command")

    def verify_release(self):
        with patch.object(publisher, "ANDROID_HOTFIX", False), patch.object(publisher.subprocess, "run", side_effect=self.run_command):
            publisher.verify()
        package=publisher.FILES/"Unbound-beta7-Android-ModSdk.zip"
        sdk.verify(package,COMMIT,publisher.FILES/"Unbound-Android-beta7.apk")
        sums=(publisher.FILES/"SHA256SUMS.txt").read_text()
        self.assertIn(hashlib.sha256(package.read_bytes()).hexdigest()+"  "+package.name,sums)
        self.assertEqual(len(sums.splitlines()),4)
        self.assertTrue(self.seen_sdk_scan)

    def test_older_build_gets_exact_sdk_and_checksum(self): self.verify_release()
    def test_build_supplied_sdk_is_verified(self): self.built_sdk=True;self.verify_release()
    def test_build_supplied_sdk_revision_must_match(self):
        self.built_sdk=True;self.bad_sdk=True
        with patch.object(publisher,"ANDROID_HOTFIX",False),patch.object(publisher.subprocess,"run",side_effect=self.run_command):
            with self.assertRaises(ValueError): publisher.verify()


if __name__ == "__main__": unittest.main()
