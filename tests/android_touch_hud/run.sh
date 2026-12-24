#!/usr/bin/env bash
# Host-side regression checks for the touch HUD. No ROM, no Android SDK.
# Usage: bash tests/android_touch_hud/run.sh [scratch-dir]
# Set TOUCH_HUD_REQUIRE_JAVA=1 to fail instead of skipping TouchLayoutCheck
# when javac is unavailable (CI does this after actions/setup-java).
#
# floating_editors.cpp is intentionally not run here: it needs
# ship/window/gui/MobileGuiInput.h from the libultraship submodule plus the
# ImGui sources, so it cannot build standalone like the checks below.
set -euo pipefail

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
scratch="${1:-$(mktemp -d)}"
mkdir -p "$scratch"
cxx="${CXX:-c++}"
# -UNDEBUG: these checks are assert()-based; never let a stray -DNDEBUG
# turn them into no-ops.
flags=(-std=c++20 -O0 -UNDEBUG -I"$root" -I"$root/soh")

for test in apple_layout bindings combo_labels geometry ocarina right_stick tvos_network; do
    "$cxx" "${flags[@]}" "$root/tests/android_touch_hud/$test.cpp" -o "$scratch/$test"
    "$scratch/$test"
    echo "PASS: android_touch_hud/$test"
done

"$cxx" "${flags[@]}" -DCVAR_PREFIX_SETTING='"gSettings"' \
    "$root/tests/android_touch_hud/mod_touch.cpp" \
    "$root/soh/soh/ModApi/Touch/ModTouch.cpp" -o "$scratch/mod_touch"
"$scratch/mod_touch"
echo "PASS: android_touch_hud/mod_touch"

python3 "$root/tests/android_touch_hud/ios_face_buttons.py" --scratch "$scratch/ios-face-buttons"

if command -v javac >/dev/null 2>&1; then
    mkdir -p "$scratch/java"
    javac -d "$scratch/java" \
        "$root/Android/app/src/main/java/com/dishii/soh/TouchLayout.java" \
        "$root/Android/app/src/main/java/com/dishii/soh/TouchBindings.java" \
        "$root/tests/android_touch_hud/TouchLayoutCheck.java"
    java -cp "$scratch/java" com.dishii.soh.TouchLayoutCheck
    echo "PASS: android_touch_hud/TouchLayoutCheck"
elif [ "${TOUCH_HUD_REQUIRE_JAVA:-0}" = "1" ]; then
    echo "FAIL: javac not found but TOUCH_HUD_REQUIRE_JAVA=1" >&2
    exit 1
else
    echo "SKIP: android_touch_hud/TouchLayoutCheck (javac not found)"
fi
