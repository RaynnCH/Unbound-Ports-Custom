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

Still missing / later host hooks (generic):
- Touch controls overlay is host/Java; a mod cannot replace it. Needs a
  generic touch-layout/input hook if ReDemake touch moves to the mod.
- Full pause replacement: SDK adds layout pages, not a whole pause.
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
