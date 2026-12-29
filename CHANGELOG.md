# Unboundr changelog

Unboundr is RaynnCH's Android build of linkzenic's Unbound ports (skijer's Unbound
mod framework on Harbour Masters' Ship of Harkinian) with the ReDemake feature set.
Two APK variants carry the same features and identity
(package `com.raynnch.unboundr`, data `/sdcard/Unboundr`):

- **No-inject** (`redemake/o2r` branch): host APK + separate `redemake.o2r` mod file
  in `/sdcard/Unboundr/mods/`. Without the mod file the game is vanilla Unbound.
- **Inject** (`redemake/apk` branch): ReDemake embedded in the APK, no mod file needed.

Release assets: `Unboundr-no-inject_arm64.apk`, `Unboundr-inject_arm64.apk`,
`redemake.o2r`, `redemake.o2r.sha256`. The `Unbound-Support` CI artifact is a build
input and is never installed. Bring your own supported Ocarina of Time game data.

## Unreleased — NEI-Store listing, release packaging, Sprint restart fix

- Sprint no longer dies after a restart while its setting stays on: the player-update
  hook is always registered and checks the setting every tick, instead of being
  registered conditionally before the mod had loaded.

- ReDemake is listed in the in-game NEI-Store beside skijer's catalog and linkzenic's
  verified Android mod catalog, which stay merged and update without a new APK.
  No-inject shows it Installed when `redemake.o2r` is in the mods folder; inject shows
  it as included with the APK. It is not downloaded from either catalog.
- README now documents Unboundr, both APK variants, and the full feature list;
  this changelog records the feature history.

## 2026-12-29 — Android mod catalog and system mic indicator (runs #120/#121)

- Both APKs merge linkzenic's verified Android mod catalog into NEI-Store
  (the embedded base gained the catalog wiring it was missing), so Android mod
  updates arrive without updating the APK.
- The custom red mic indicator from the host mic API is off on Android in both APKs;
  only the Android system mic indicator is shown.
- Skip Overlay on Interpolated Frames (runs #116/#117) was reverted (#118/#119):
  at 60 fps the overlay flickered and the gain was small. 40 fps stays the
  recommended smooth setting; 60 fps renders three full sub-frames per 20 Hz tick.

## 2026-12-28 — Generic-host fixes (run #113, candidate)

- `redemake.o2r` no longer force-closes the load screen on generic Unbound hosts
  (language slot kept in range) and falls back to the GameCube touch base where the
  host has no touch-style registration. Full features on generic hosts wait for
  upstream adoption of the generic hooks.
- Map Menu and Climb Jump experiments were removed after device testing; neither
  ships. A 32-bit Android TV build (`tv/armeabi-v7a`, run #107) installs and extracts
  but force-closes at boot on the test TV; parked pending logs.

## 2026-12-27 — Private source, generic mod, TV launcher (runs #90–#102)

- All ReDemake source moved to a private repository; public branches carry host and
  workflow only, and public CI builds both APK variants and `redemake.o2r` from it.
  Separate artifacts: APK, `redemake-o2r-<run>` (mod + sha256).
- `redemake.o2r` registers its own ReDemake tab on generic hosts (device-proven in
  linkzenic's APK, run #94) and degrades safely where host hooks are absent:
  menu/toggles, Sprint, QoL, Journal page, modern binding, pause/HUD overlay,
  Indonesian, mic ocarina. Generic host hooks (kaleido/file-choose, HUD veto, touch
  pointer, overlay primitives, touch-style/language registration, named actions,
  glyph query, ocarina-note injection, item assign) landed in the Unboundr host
  (run #102).
- Quick-switch ring rotates with the left analog (device-proven, runs #96/#97).
- Android TV leanback launcher entry and banner added to both APKs.
- Glass/tabbed-Glass pause dropped by decision; the ReDemake tabbed pause stays.

## 2026-12-26 — Modern binding and file select (runs #54–#76)

- Modern binding settled and device-tested working (run #59): A interact/roll,
  hold-after-roll sprint, B put away/dodge/back, X attack only, Y jump, LT/L2
  lock-on + auto shield, RB/R1 manual shield only, RT/R2 tap corner item / hold aim,
  LB quick-switch, D-pad items replacing C-buttons, Select tap Map / hold Journal,
  Start tap Pause / hold Debug. Profiles ReDemake/Classic/GameCube/Custom; touch and
  glyphs sync through Auto HUD; corner slot is RT/R2/ZR, never RS.
- Gold file-select accepted on device (run #74).
- Ocarina: Android Back puts the ocarina away, song-menu B only closes the menu,
  wave rings and rising notes while playing, no custom mic indicator (run #76,
  device-proven through #77).

## 2026-12-21 to 2026-12-25 — Unboundr identity and ReDemake port

- Forked linkzenic's Unbound-Ports as Unboundr: package `com.raynnch.unboundr`,
  label Unboundr, data `/sdcard/Unboundr`, dedicated signing key, extraction
  device-proven (run #7).
- ReDemake ported from gameplay-overhaul-933 at 100% behaviour parity target,
  Sprint included, ragdoll excluded: tabbed pause with Journal, tap-to-equip,
  Auto HUD, fifth ReDemake touch style, mic ocarina with host-held mic permission,
  Indonesian in Settings → General → Language, ReDemake tab beside Enhancements.
- Split into balanced twins: `redemake/apk` embedded and `redemake/o2r` separate
  mod file, same features, differing only in delivery (runs #77–#89; #77/#78
  device-proven).

## Credits

Harbour Masters (Ship of Harkinian), skijer (Unbound mod framework and Mod SDK),
linkzenic (Android/iOS/tvOS ports and verified Android mod catalog),
BluetufieBugado (original Shipwright-ReDemake reference), and the original mod,
texture, and model authors. ReDemake/Unboundr changes are RaynnCH's.
