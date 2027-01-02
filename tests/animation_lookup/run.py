"""Compile the real animation entry points against a small, ROM-free resource mock."""
from pathlib import Path
import re
import subprocess
import tempfile

root = Path(__file__).resolve().parents[2]
source = (root / "soh/src/code/z_skelanime.c").read_text()


def function(name):
    # Select the definition, not an earlier call from a wrapper.
    start = re.search(r"^[a-zA-Z_][\w *]* " + re.escape(name) + r"\(", source, re.M).start()
    return source[start:source.index("\n}", start) + 2]


functions = [
    "Animation_ResolveHeader", "LinkAnimation_ResolveHeader", "SkelAnime_ResolveHeader",
    "Animation_GetLength", "Animation_GetLastFrame",
    "SkelAnime_GetFrameData", "AnimationContext_SetLoadFrame", "LinkAnimation_Change",
    "Animation_ChangeImpl", "Animation_Change",
]
with tempfile.TemporaryDirectory() as temp:
    folder = Path(temp)
    (folder / "animation.inc").write_text("\n".join(map(function, functions)))
    exe = folder / "check"
    subprocess.run(["cc", "-std=c11", "-I", folder, Path(__file__).with_name("lookup.c"), "-o", exe], check=True)
    subprocess.run([exe], check=True)
