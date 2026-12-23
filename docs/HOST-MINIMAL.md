# Host minimal + redemake.o2r

Architecture: a thin Unboundr host APK (identity, extraction, Android mod
support) plus ReDemake as a native mod (`mod-sdk/mods/redemake`), every
feature behind its own toggle under Enhancements > ReDemake. The host stays
close to upstream so linkzenic/skijer updates merge cleanly.

## Audit (2026-12-23, basis custom/unboundr = main + identity/extraction)

Already in the host, no work needed:
- Native Android mod loader: `soh/soh/ModApi/AndroidModLibrary.cpp`
  (android_dlopen_ext from the .o2r image), `ModLoader.cpp` policy
  open/ask/signed (`UNBOUND_MOD_POLICY`, default open).
- Signing/trust: `ModApi/ModTrust` with a trusted Android mod key;
  NEI-Store Android catalog merge in `ModApi/ModStore`.
- Mod menu widgets/sidebars, pause layout pages, microphone service
  (`OpenMicrophone/ReadMicrophone/CloseMicrophone` + permission prompt +
  recording indicator), message registration, labels per language.
- `mod-sdk/` in tree with templates and Android build docs.

Host delta in this branch (generic, not ReDemake-specific):
- `RECORD_AUDIO` permission enabled in the manifest.
- `MainActivity` runtime-permission helpers (ask once per session).
- `Microphone.cpp` Android gate: returns PENDING/DENIED to the mod until
  the Android permission is granted, then SDL capture proceeds.
- `scripts/package-android-host-sdk.py`: builds the host SDK zip
  (libsoh.so + android-host.json) from our own APK for mod builds.
- `mod-sdk/mods/redemake`: skeleton mod, one master toggle, declares the
  microphone permission. Proof-of-load target.
- Generic alternative-ocarina-input hooks (`OnOcarinaResolveInput` /
  `OnOcarinaResolveSongMatch`, contract in
  `soh/ModApi/OcarinaInput/OcarinaInput.h`): a mod offers notes
  (practice/mute-echo/lenient flags) and proposes forgiving song matches;
  the host keeps VB checks, sharp/flat, validation and played-song state.
- Generic mod overlay primitive (`RegisterOverlay` + `QueueButtonPress`,
  appended to `SOHModApi`; contract in `soh/ModApi/Overlay/ModOverlay.h`):
  per-frame screen-space draw via a host GuiWindow bridge, unclaimed-touch
  pointer events from `IntegratedTouchView`, and contextual Android Back
  (`MainActivity.onBackPressed` -> `integratedBackPressed` -> overlays ->
  SDL) with one-frame pad-button injection for OK/Back chrome.
- `mod-sdk/mods/redemake/mic_ocarina.c`: MicOcarina port (YIN pitch,
  auto-octave, noise gate, stability vote, lenient match, pill/streaks,
  calibration, tap-pill Practice, Back puts ocarina away) on the hooks
  above; settings keep the 933 `gSettings.CustomOcarina.Mic*` CVars.

Generic host hooks added for the ReDemake mod (all append-only in
`SOHModApi`, documented in `mod-sdk/docs/HOOKS.md`):
- Resolution claim: `GetResolutionState` / `RequestResolutionScale` /
  `ReleaseResolutionScale` (`ModApi/Resolution`), applied in `RunCommands`
  after each presented frame, capped by the player's slider, restored on
  release; `OnRenderFrameUpdate(frameTimeSeconds)` at presentation rate.
  The mod's Adaptive Resolution controller drives it.
- Aim: `OnCameraResolveFreeAim` (shoulder/distScale/FOV/transition speed
  into `Camera_Free` from `Camera_Parallel1`) and
  `OnPlayerResolveAimDirection` (after the vanilla aim math in
  `func_8084ABD8`) for third-person aim FOV + walk-while-aiming.
- `VB_KING_ZORA_1PT0` + the 1.0 talk/attention call sites in `z_en_kz.c`.
- `VB_AUDIO_SPLIT_BGM_CHANNELS` + the streamed-sequence registry
  (`Enhancements/audio/StreamedMusic`), recorded in `audio_load.c` for both
  custom and foreign sequences; an empty BGM player is never split.
- Gamepad layout services `host.gamepad.applyBindings` /
  `host.gamepad.getSdlButton` (`ModApi/ModGamepad`), for the gamepad/ocarina
  preset buttons.
- Binding read: `GetBindingLabel` / `GetBindingConflicts` (gamepad, then
  touch slot, then keyboard/mouse; Xbox/PlayStation/Nintendo families).

Still missing / later host hooks (generic):
- Touch live control rects back into mods (overlay anchoring), ocarina-note
  and quick-select-ring layout modes. The generic touch hook itself exists:
  `RegisterTouchStyle`/`RegisterTouchAction` (host renders, edits and
  persists a mod-defined layout; utility controls dispatch to mod
  callbacks on the game thread), and `mod-sdk/mods/redemake/touch.c`
  registers the ReDemake style + Aim/Map/Journal/Navi utility bar through
  it. See `mod-sdk/docs/TOUCH.md`.
- Full pause replacement: SDK adds layout pages, not a whole pause.
- Touch controls overlay is host/Java; a mod cannot replace it. Needs a
  generic touch-layout/input hook if ReDemake touch moves to the mod.
- Pause replacement (generic): `RegisterPauseReplacement` + `Pause*` services
  (`soh/soh/ModApi/Pause/`, docs in `mod-sdk/docs/PAUSE.md`). One mod owns the
  interactive pause update/draw and optionally the save panel; the host keeps
  open/close/save/game-over, vanilla page content/equip and save transitions.
  `OnSavePromptInput` rewrites the Better Save choice (B = No / Continue).
  ReDemake uses it for the tabbed pause + Map Remake (`pause_map.c`).
- Whole-game language: message/label APIs exist per entry; a selectable
  Indonesian table needs a host language slot or bulk override hook.
- CI: publish the host SDK artifact from the Android build and build
  redemake.o2r against it (workflow change, pushed by the repo owner).
- Signing redemake.o2r for signed-policy builds.

## Proof steps
1. Build host APK, package SDK zip from it.
2. Build redemake.o2r for android_arm64 against that libsoh.so
   (mod-sdk/docs/ANDROID.md), run tools/check_mod_binary.py.
3. Drop redemake.o2r in /sdcard/Unboundr/mods/, launch, check the log
   line and the Enhancements > ReDemake toggle.

## Touch style tables audit (run #10 rule)

Every table/loop/switch indexed by touch style, and how a dynamic mod
style id (>= 4, max 7) flows through it. Rule: no table may throw, yield
a null label, or silently clamp a registered style into a host style;
startup builds every label up front, including for unselected styles.

| Site | Before | Now |
| --- | --- | --- |
| `TouchHudBindings.h` `BindingCvar[4][16]`, `JumpCvar[4]` (`.at()` threw) | host ids only | total via `HostStyle()` clamp; registry wrappers key CVars by style key |
| `TouchHudBindings.h` `DefaultAction`, `JumpIndex[3][3]` | style branches 1-3 | clamped host fallback; registry defaults from control definitions, fixed jump control supported |
| `TouchHudLayout.h` `build(style)` | returned empty outside 1-3, Modern else-branch | custom-control build (inherit-base or full layout), base style drives geometry branches |
| `TouchHud.cpp` `GetBindings` clamp 0..3, right-stick style 1/2, Classic checks | dynamic id became Modern/Classic | clamp 0..7, registry bindings, right stick + Classic follow resolved/base style |
| `SohMenuSettings.cpp` `touchStyleMap`, `labels[3][16]`, `touchJumpButtons[3]`, `touchBindingSnapshot[4]`, loops 1..3, clamps 0..3/1..3 | run #10 crash class | combobox rebuilt from registry per draw (+ "unavailable" entry), widgets pre-built for ids 1..7 with registry labels/CVars in PreFunc, snapshot `[8][16]`, Manual Jump added to action map |
| `ControllerHud.cpp` Modern check `style == 3` | dynamic id missed | base style == Modern |
| `MainActivity.java` mode clamp 0..3, preference | dynamic id became Modern | clamp 0..7, resolved-style/generation polling, placement key from native |
| `IntegratedTouchView.java` mode 1/2/else-Modern branches, `preset+mode`, mode==3 draw checks | dynamic id rendered Modern | effective (base) mode for geometry/draw, custom controls applied by key, `preset.<style-key>`, utility dispatch, fixed controls un-hideable |
| `TouchBindings.java` KEYS/MASKS/slot | action-indexed, in sync with C++ | unchanged; verified lengths/actions match `TouchHudBindings.h` |
| `TouchLayout.java` key regex `[a-z]{1,16}` | mod keys dropped | `[a-z0-9_]{1,24}` |
| `SOHIntegratedTouchControls.mm` clamp 0..3, `LayoutKey(style)`, style==3 checks | dynamic id became Modern | clamp 0..7, placement by style key, effective style, custom build + dispatch, resolved polling in tick |
| `bootcommands.c` iOS raw style | unclamped | configure clamps 0..7; tick resolves by key |
