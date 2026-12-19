"""Build each catalog target separately and keep upstream's diagnostics."""
from pathlib import Path
import json
import os
import re
import subprocess
import sys

root = Path.cwd()
sys.path.insert(0, str(root / "trusted/mod-sdk/tools"))
from build_catalog import source_hashes
from check_mod_binary import check_package

entries = json.loads((root / "audit/catalog-input.json").read_text())
sources = root / "submitted/mod-sdk/mods"
hashes = source_hashes(sources)
assert len(entries) == 116 and set(entries) == set(hashes)
out = root / "results"
(out / "logs").mkdir(parents=True)
rows = []
for name, entry in entries.items():
    log = out / "logs" / (name + ".txt")
    messages = []
    if entry["source_hash"] != hashes[name]:
        status = "source mismatch"
    else:
        with log.open("w") as stream:
            result = subprocess.run(["cmake", "--build", "build", "--target", name, "--parallel", "4"],
                                    stdout=stream, stderr=subprocess.STDOUT)
        if result.returncode:
            status = "build failed"
            messages = [line.strip() for line in log.read_text(errors="replace").splitlines()
                        if re.search(r"error:|undefined reference|Error:|Traceback|Exception:|ValueError:", line)]
        else:
            package = root / "build/packages/Release" / (name + ".o2r")
            try:
                messages = check_package(package)
                status = "binary check failed" if messages else "pass"
            except Exception as exc:
                status = "binary check failed"
                messages = [str(exc)]
        if status == "pass":
            log.unlink()
    rows.append(dict(mod=name, version=entry["version"], status=status, diagnostics=list(dict.fromkeys(messages))))
    print(f"{len(rows)}/{len(entries)} {name}: {status}", flush=True)
(out / "results.json").write_text(json.dumps(rows, indent=2) + "\n")
passed = sum(r["status"] == "pass" for r in rows)
with open(os.environ["GITHUB_STEP_SUMMARY"], "a") as f:
    print(f"{passed} of {len(rows)} published mods built for Android ARM64 and passed the upstream binary check.", file=f)
