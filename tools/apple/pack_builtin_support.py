"""Package the quest declaration and portable conversion instructions."""
import json, sys, zipfile
from pathlib import Path
manifest = json.loads(Path(sys.argv[1]).read_text())
assert "binaries" not in manifest
with zipfile.ZipFile(sys.argv[2], "w", compression=zipfile.ZIP_DEFLATED) as archive:
    info = zipfile.ZipInfo("manifest.json", (2026, 1, 1, 0, 0, 0))
    info.compress_type = zipfile.ZIP_DEFLATED
    archive.writestr(info, json.dumps(manifest, sort_keys=True).encode())
    with zipfile.ZipFile(sys.argv[3]) as support:
        recipe = zipfile.ZipInfo("missinglink/porter/layer.pack", (2026, 1, 1, 0, 0, 0))
        recipe.compress_type = zipfile.ZIP_DEFLATED
        archive.writestr(recipe, support.read(recipe.filename))
