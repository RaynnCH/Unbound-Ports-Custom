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

root = Path(__file__).resolve().parents[1]
version = json.loads((root / 'port-version.json').read_text())
parser = argparse.ArgumentParser()
parser.add_argument('platform', choices=['android', 'iOS', 'tvOS'])
parser.add_argument('--output-dir', type=Path, default=root / 'dist')
args = parser.parse_args()
platform = args.platform
assert os.environ.get('GITHUB_REPOSITORY', 'RaynnCH/Unbound-Ports-Custom') == 'RaynnCH/Unbound-Ports-Custom'
out = args.output_dir.resolve()
out.mkdir(exist_ok=True)
if platform == 'android':
    directory = root / 'Android/app/build/outputs/apk/debug'
    listing = json.loads((directory / 'output-metadata.json').read_text())
    entry = listing['elements'][0]
    assert listing['applicationId'] == 'com.raynnch.unboundr'
    assert entry['versionCode'] == version['build_number']
    assert entry['versionName'] == f"unbound{version['version']}-{version['channel']}"
    apk = directory / entry['outputFile']
    tools = Path(os.environ['ANDROID_HOME']) / 'build-tools/35.0.0'
    badging = subprocess.check_output([str(tools / 'aapt'), 'dump', 'badging', str(apk)], text=True)
    assert 'application-debuggable' not in badging, 'APK must not be debuggable'
    certs = subprocess.check_output([str(tools / 'apksigner'), 'verify', '--print-certs', str(apk)], text=True)
    digest = re.search(r'certificate SHA-256 digest: (\w+)', certs).group(1)
    assert digest == (root / 'Android/signing-certificate.sha256').read_text().strip()
    run_number = os.environ.get('GITHUB_RUN_NUMBER', 'local')
    target = out / f'unboundr-android-{run_number}_armv64.apk'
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
with tempfile.TemporaryDirectory() as scratch:
    command = [sys.executable, str(root / 'scripts/verify-release-privacy.py'), str(target),
               '--report', str(out / f'privacy-{platform}.json')]
    private_values = os.environ.get('PRIVATE_VALUES')
    if os.environ.get('GITHUB_ACTIONS') == 'true' and not private_values:
        print('WARNING: PRIVATE_VALUES is empty; private-value scan skipped', file=sys.stderr)
    if private_values:
        values_file = Path(scratch) / 'values.json'
        values_file.write_text(private_values)
        command.extend(['--private-values', str(values_file)])
    subprocess.run(command, check=True)
(out / (target.name + '.sha256')).write_text(hashlib.sha256(target.read_bytes()).hexdigest() + '  ' + target.name + '\n')
print(f'PASS: {platform}, build {version["build_number"]}, identity/signing/privacy verified')
