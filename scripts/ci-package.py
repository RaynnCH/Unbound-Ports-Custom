"""Validate mobile build artifacts without publishing releases or release notes."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import plistlib
import re
import shutil
import subprocess
import sys
import tempfile
import zipfile
import android_mod_sdk

root = Path(__file__).resolve().parents[1]
version = json.loads((root / 'port-version.json').read_text())
parser = argparse.ArgumentParser()
parser.add_argument('platform', choices=['android', 'iOS', 'tvOS'])
parser.add_argument('--output-dir', type=Path, default=root / 'dist')
args = parser.parse_args()
platform = args.platform
assert os.environ.get('GITHUB_REPOSITORY', 'linkzenic/Unbound-Ports') == 'linkzenic/Unbound-Ports'
out = args.output_dir.resolve()
out.mkdir(exist_ok=True)
if platform == 'android':
    directory = root / 'Android/app/build/outputs/apk/debug'
    listing = json.loads((directory / 'output-metadata.json').read_text())
    entry = listing['elements'][0]
    assert listing['applicationId'] == 'com.linkzenic.unbound.localtest'
    assert entry['versionCode'] == version['build_number']
    assert entry['versionName'] == f"unbound{version['version']}-{version['channel']}"
    apk = directory / entry['outputFile']
    tools = Path(os.environ['ANDROID_HOME']) / 'build-tools/35.0.0'
    certs = subprocess.check_output([str(tools / 'apksigner'), 'verify', '--print-certs', str(apk)], text=True)
    digest = re.search(r'certificate SHA-256 digest: (\w+)', certs).group(1)
    assert digest == (root / 'Android/signing-certificate.sha256').read_text().strip()
    target = out / 'Unbound-Android.apk'
    shutil.copy2(apk, target)
else:
    target = out / f'Unbound-{platform}.ipa'
    with zipfile.ZipFile(target) as archive:
        names = archive.namelist()
        info = plistlib.loads(archive.read('Payload/Unbound.app/Info.plist'))
        assert info['CFBundleVersion'] == str(version['build_number'])
        assert info['CFBundleShortVersionString'] == version['version']
        assert info['CFBundleIdentifier'] == f"com.linkzenic.unbound.{platform.lower()}"
        assert info['SOHCloudKitProvisionedBuild'] is False
        assert not any('embedded.mobileprovision' in name or '/_CodeSignature/' in name for name in names)
targets = [(target, f'privacy-{platform}.json')]
if platform == 'android':
    commit = subprocess.check_output(['git', '-C', str(root), 'rev-parse', 'HEAD'], text=True).strip()
    sdk = android_mod_sdk.create(target, out / 'Unbound-Android-ModSdk.zip', commit)
    targets.append((sdk, 'privacy-android-sdk.json'))
with tempfile.TemporaryDirectory() as scratch:
    values_file = Path(scratch) / 'values.json'
    private_values = os.environ.get('PRIVATE_VALUES')
    if private_values:
        values_file.write_text(private_values)
    for package, report in targets:
        command = [sys.executable, str(root / 'scripts/verify-release-privacy.py'), str(package),
                   '--report', str(out / report)]
        if private_values:
            command.extend(['--private-values', str(values_file)])
        subprocess.run(command, check=True)
        (out / (package.name + '.sha256')).write_text(hashlib.sha256(package.read_bytes()).hexdigest() + '  ' + package.name + '\n')
print(f'PASS: {platform}, build {version["build_number"]}, identity/signing/privacy verified')
