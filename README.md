**English** | [Bahasa Indonesia](README.id.md)

# Unboundr — Ship of Harkinian: Unbound with ReDemake

Unboundr is RaynnCH's Android build of [linkzenic's Unbound ports](https://github.com/linkzenic/Unbound-Ports)
(base: skijer's Unbound mod framework on Harbour Masters' Ship of Harkinian), with the
**ReDemake** feature set on top: a native-Android feel for Ocarina of Time instead of
emulator-style controls.

- Package: `com.raynnch.unboundr` · Data folder: `/sdcard/Unboundr` · Mods: `/sdcard/Unboundr/mods/`
- Bring your own supported Ocarina of Time game data; no ROM or game archive is included.
- Full feature list and history: [CHANGELOG.md](CHANGELOG.md)

## Downloads — two APK variants, one mod file

| File | What it is | Install |
| --- | --- | --- |
| `Unboundr-no-inject_arm64.apk` | Host APK **without** ReDemake built in (`redemake/o2r` branch) | Install the APK, then place `redemake.o2r` in `/sdcard/Unboundr/mods/` and restart. Without the mod file the game is vanilla Unbound (mic permission aside). |
| `Unboundr-inject_arm64.apk` | Host APK with ReDemake **embedded** (`redemake/apk` branch) | Install the APK only. No mod file needed. |
| `redemake.o2r` (+ `redemake.o2r.sha256`) | The ReDemake mod file for the no-inject APK | Copy to `/sdcard/Unboundr/mods/`, restart, enable it in the Mod Menu. |

Both APKs carry the same ReDemake features and the same identity; they differ only in
delivery (separate mod file vs embedded). Do not install the `Unbound-Support` artifact.

## ReDemake features

- **Modern binding** — A interact/roll (hold after roll to sprint), B put away/dodge/back,
  X attack, Y jump, LT/L2 lock-on with auto shield, RB/R1 manual shield, RT/R2 tap for the
  corner item and hold to aim, LB quick-switch ring (analog rotates it), D-pad items
  replacing the C-buttons, Select tap Map / hold Journal, Start tap Pause / hold Debug.
  Profiles: ReDemake, Classic, GameCube, Custom.
- **Tabbed pause** in the original ReDemake style, with Journal replacing Options:
  tap items/equipment to equip, tap Save/Load, contextual Back/OK.
- **Journal** with Main/Side Quest guides and live collection progress.
- **Auto HUD** — button glyphs follow the live binding and the Xbox/PlayStation/Switch
  layout; the corner item slot is RT/R2/ZR, never RS (RS stays camera).
- **Touch controls** — ReDemake is a fifth touch style beside the linkzenic styles
  (Classic/N64/GameCube/Modern stay as upstream), with Aim/Map/Journal/Navi buttons and
  native touch in pause. Edit Layout can move, resize, and hide controls.
- **Mic ocarina** — hum or play notes live, note by note; settings stay reachable while
  playing, Back puts the ocarina away. Only the Android system mic indicator is shown.
- **Sprint**, gold file-select, quick-switch ring, and the ReDemake settings tab beside
  Enhancements (Settings → Enhancements → ReDemake).
- **Indonesian language** selectable in Settings → General → Language; Journal, dialog,
  pause, and file select follow it.
- **NEI-Store** — skijer's catalog plus linkzenic's verified Android mod catalog are
  merged in-game, so Android mod updates arrive without a new APK. ReDemake itself is
  listed in the store as included with Unboundr.
- **Android TV** leanback launcher entry and banner (arm64; a separate 32-bit TV build
  lives on the `tv/armeabi-v7a` branch).

## Screenshots

Device captures from Unboundr. The NEI-Store cell is still a placeholder.

| Auto HUD | Tabbed pause | Journal |
| --- | --- | --- |
| ![Auto HUD](docs/images/hud.svg) | ![Tabbed pause](docs/images/tabbed-pause.svg) | ![Journal](docs/images/journal.svg) |
| **Mic ocarina** | **Touch controls** | **File select** |
| ![Mic ocarina](docs/images/mic-ocarina.svg) | ![Touch controls](docs/images/touch-controls.svg) | ![File select](docs/images/file-select.svg) |
| **ReDemake settings** | **Sprint settings** | **NEI-Store** |
| ![ReDemake settings](docs/images/redemake-settings.svg) | ![Sprint settings](docs/images/sprint-settings.svg) | ![NEI-Store placeholder](docs/images/nei-store.svg) |

Known limits: 60 fps interpolation renders three full sub-frames per 20 Hz tick, so
40 fps is the smooth setting on most phones (lower the internal resolution, MSAA 1 is
already off, Match Refresh Rate off). A green CI build proves compile/packaging only;
device behaviour is confirmed by testing.

---

# Ship of Harkinian: Unbound

Linkzenic’s ports of **Ship of Harkinian: Unbound** for Android, iOS and tvOS.

Beta builds are available for Android, iOS and tvOS.

[Unbound](https://github.com/skijer/Shipwright/tree/unbound-modapi) expands Ship of Harkinian with a modding framework for gameplay changes, custom items, actors, worlds, and more. The Android port includes these modding features, controller support, touch controls, and menus adapted for Android.

## Android setup

The app and its default data folder are named **Unbound**. On update, the former Android default `Unbound-Preview` is renamed in place to `Unbound`, preserving saves, mods and settings. Custom data locations stay as selected. If both folders already exist, the app keeps using the old location and preserves both folders.

You’ll need:

- A 64-bit ARM Android device running Android 7.0 or newer.
- Your own supported Ocarina of Time game data.
- A controller, or the included touch controls.


1. Install the Android APK and grant the storage access requested during setup.
2. Follow the game-data setup prompts, or place a compatible `oot.o2r` in your selected data folder. Unbound prepares its converted game data when needed.
3. Open the game, configure your controls, and create a save file.

Android uses **internal shared storage → Unbound** (`/sdcard/Unbound`) by default. If you choose a different data location, use that folder instead. Saves are kept in its `Save` folder; user mods go in `mods`.

For supported OoT ROM hashes, see [supportedHashes.json](docs/supportedHashes.json). Original OoT ROMs and base game archives are not included with the app.

## iOS and tvOS setup

Sign and sideload the appropriate IPA using your usual Apple installation tool. Each app has its own data folder and save files.

On iOS, place your OoT ROM in Unbound’s folder in Files. On tvOS, upload it as game data through the app’s file-transfer page from a browser on the same network. Open Unbound and follow the base game setup. Existing game archives also go in the game-data folder. Graphics packs go in `mods` or `mods/graphics`.

External native gameplay plugins and NEI-Store downloads are available on Android; Apple builds support texture packs and the game support compiled into the app. The in-app Missing Link HD downloader is currently Android-only.

## Mods and NEI-Store

The in-game **NEI-Store** uses [Skijer’s upstream catalog](https://github.com/skijer/Shipwright/releases/tag/mods).

Gameplay mods need an Android build compatible with this port. A Windows, Linux, or macOS mod binary will not run on Android, even if it comes in an `.o2r` package. Many upstream mods still need Android builds; being listed in the store does not mean a mod is Android-compatible.

You can also place compatible Android mod packages in your data folder’s `mods` directory. Close and reopen the app after adding or changing mods.

For mod creators, the [Unbound Mod SDK](mod-sdk/README.md) documents the API and mod structure. Android versions are built by our [automatic mod catalog](https://github.com/linkzenic/Unbound-Android-Mods); mod authors do not need an Android toolchain or SDK. Developers working on the Android port can find the matching [Android mod SDK download](https://github.com/linkzenic/Unbound-Android-Mods#android-mod-sdk) in the developer README.

## Texture and model packs

Compatible Ship of Harkinian texture and model packs can be placed in `mods`, including OoT Reloaded and optional 3DS packs.

To reuse packs already installed for SoH, set **Shared graphics folder** in the Mod Menu to that folder—for example, `/sdcard/SOH/mods`. The files stay in place. Avoid loading the same pack through both a shared folder and a local copy.

Bundled compatibility packs contain resource references, not Reloaded texture pixels. For the additional Missing Link artwork, open **Enhancements → Missing Link → Missing Link HD textures…**. This download appears when the Missing Link game archive is installed; no save file is required. Unbound downloads the required PNGs directly from Reloaded’s GitHub and builds the pack on your device. Save, close, and reopen the app after completion. Existing user graphics keep their priority. See [the download guide](docs/MISSING_LINK_HD_DOWNLOAD.md) for storage, retry, and coverage details.

The top of the enabled mod list has higher priority. Keep your preferred texture/model packs above Reloaded if you want them to override it. Restart the app after changing packs or their order.

## Controls and settings

Use a controller or the included touch controls. Controller bindings and touch layouts can be adjusted in settings. Enable **Free Look** for right-stick camera control.

Menus and floating editors capture touch input while you’re using them, so the gameplay controls do not interfere.

## Setting up ROM hacks

After setting up the base game, open **Settings → ROM Hacks** and choose **Dawn & Dusk** or **The Missing Link**. Both use an original, unmodified **Ocarina of Time USA 1.0** ROM in `.z64`, `.n64`, or `.v64` format. On Android, select the ROM if prompted. On iOS, place it in the Unbound data folder in Files. On tvOS, upload it as game data using the transfer page.

Unbound downloads the selected game's patch from its creators and builds the O2R on your device. After setup finishes, close and reopen Unbound and choose the quest when creating a save. **New Master Quest** is included and can be selected as soon as base game setup is complete.

## Saves, updates, and bug reports

Save in-game before closing the app or changing mods. Before updating, back up your data folder, especially `Save`, settings, and user mods. Install a compatible update over the existing app rather than uninstalling it first.

Unbound checks [GitHub Releases](https://github.com/linkzenic/Unbound-Ports/releases) in the background at launch. This includes beta releases. An alert appears only for a newer installer for your platform. If you're offline, you can keep playing.

- **Android:** Choose **Download**, save your game, then choose **Install**. The app verifies the APK's SHA-256, package name, newer build number, version and signing certificate. Android may ask you to allow installs from Unbound. Return to the app and confirm **Update** in the system installer. If the check fails, keep your existing installation and saves.
- **iOS and tvOS:** The alert tells you when a new IPA is available. Update with your usual sideloading tool. On iOS, **View release** opens the download page.

For bugs, open an [issue here](https://github.com/linkzenic/Unbound-Ports/issues). Include your device, Android version, app version, enabled mods, and what happened. Logs are in your data folder’s `logs` directory.

## Credits

- [Skijer and Unbound contributors](https://github.com/skijer/Shipwright) — the Unbound engine and modding framework.
- [Harbour Masters and Ship of Harkinian contributors](https://github.com/HarbourMasters/Shipwright) — the underlying game port and tools.
- [Linkzenic](https://github.com/linkzenic) — this Android adaptation and shared platform work.
- The original mod, ROM hack, texture, and model authors, including [GhostlyDark / OoT Reloaded](https://github.com/GhostlyDark/OoT-Reloaded).

See the [upstream credits](docs/CREDITS.md) and the credits supplied with individual mods and asset packs.

The Missing Link integration uses [MissingShip](https://github.com/thefriendlyhedgehog/MissingShip), with credit to its contributors and the original Missing Link team.
