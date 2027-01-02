# Initial Release

Unboundr is an Android build of The Legend of Zelda: Ocarina of Time based on
linkzenic's Unbound ports (skijer's Unbound mod framework on Harbour Masters'
Ship of Harkinian), with the ReDemake feature set built for native Android play:
direct touch, a modern controller binding, and one visual language across the
HUD, touch controls, pause menu, item assignment, and ocarina.

Bring your own supported Ocarina of Time game data. No game data is included.

## Choose one APK

Both APKs are the same app (package `com.raynnch.unboundr`, data folder
`/sdcard/Unboundr`, ARM64) and carry the same ReDemake features. They differ
only in how ReDemake is delivered. Install **one** of them:

- **`Unboundr-Vanilla_arm64.apk`** — the vanilla Unbound APK. On its own the
  game is vanilla Unbound, with no ReDemake features. To enable ReDemake, also
  download **`redemake.o2r`** below and place it in `/sdcard/Unboundr/mods/`.
  Removing that one file returns the game to vanilla.
- **`Unboundr-ReDemake_arm64.apk`** — ReDemake is already included inside the APK.
  No mod file is needed: do **not** place `redemake.o2r` in
  `/sdcard/Unboundr/mods/` for this APK. If you previously used the no-inject
  APK, rename or remove `redemake.o2r` from the mods folder before launching.

- **`redemake.o2r`** — the ReDemake mod file, only for the Vanilla APK above
  (place it in `/sdcard/Unboundr/mods/`).

If you switch between the two APKs, your saves and settings in
`/sdcard/Unboundr` stay in place. Migrating data from `/sdcard/Unbound` is
asked first and never done automatically.

## What's included

- **ReDemake tab** in Settings, beside Enhancements, holding every ReDemake
  feature toggle and profile in one place.
- **Tabbed pause menu** in the original ReDemake style, with a Journal page:
  tap items and equipment to equip them, tap Save/Load, and use contextual
  Back/OK prompts that match your controller glyphs.
- **ReDemake touch style** as a fifth touch layout beside the existing styles,
  with direct Aim/Map/Journal/Navi buttons, an Edit Layout mode (add, move,
  resize, and customize controls), and native touch in the pause menu.
- **Modern controller binding**: A interact/roll and hold-after-roll Sprint,
  B put away/dodge/back, X attack, Y jump, LT/L2 lock-on with auto shield,
  RB/R1 manual shield, RT/R2 tap for the corner item and hold to aim,
  D-pad items replacing the C-buttons, Select tap Map / hold Journal, and
  Start tap Pause / hold Debug. Touch controls and HUD glyphs follow the
  active controller through Auto HUD, and the corner slot is RT/R2/ZR.
- **Sprint**, included as part of the ReDemake movement set.
- **Quick switch**: hold LB, pick an item, release LB to equip it — with
  adjustable open/close animation and slow-motion settings.
- **Ocarina**: play with buttons, touch notes, or your microphone (note by
  note, with the Android system mic indicator only). The song list uses
  circular song icons on a parchment tab with an in-tab preview, selecting a
  song only highlights it, A plays it back at the original tempo with notes
  revealing one by one, and B goes back. While playing, small sea-wave ripples
  appear at different places behind Link; the "Wave Places" setting (1–8,
  default 6) and the song layout/wave toggle live in
  Settings → ReDemake → Ocarina.
- **HUD** without the yellow C-button cluster while ReDemake is active
  (Classic style keeps the N64 look), with quick-switch and corner-item slots.
- **Indonesian language**, selectable in Settings → General → Language; the
  Journal follows the same setting.
- **NEI-Store listing** for ReDemake beside the merged Android mod catalogs,
  which update without a new APK. The Vanilla APK shows ReDemake as
  Installed when `redemake.o2r` is in the mods folder; the ReDemake APK shows it
  as included with the APK.
- **Gold file-select screen** and an Android TV leanback launcher entry.

## Performance

This release includes the current 60fps performance work, including Dynamic
Draw Distance and a 60 FPS Safe Preset in Settings → Graphics. Performance
depends on the device, scene, draw distance, and enabled mods or texture
packs; a locked 60 FPS in every scene at maximum settings is not guaranteed.

## Install

1. Download one APK above and install it (ARM64 Android device).
2. Vanilla APK only: place `redemake.o2r` in `/sdcard/Unboundr/mods/`.
3. Launch Unboundr and provide your own supported Ocarina of Time game data
   when asked. Your data and saves live in `/sdcard/Unboundr`.

## Checksums

SHA-256 checksums for every asset are in `SHA256SUMS.txt` attached to this
release. Verify a download before installing, for example with
`sha256sum -c SHA256SUMS.txt` next to the downloaded files.

## Credits

Harbour Masters (Ship of Harkinian), skijer (Unbound mod framework and
Mod SDK), linkzenic (Android/iOS/tvOS ports and the verified Android mod
catalog), and BluetufieBugado (original Shipwright-ReDemake reference).
ReDemake and Unboundr changes are by RaynnCH.
