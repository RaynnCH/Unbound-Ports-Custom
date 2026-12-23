# Pause replacement and save prompt

One mod can own the interactive pause menu — its own tabs, layout and chrome —
while the host keeps everything that must not be reimplemented per mod: the
open/close animation and state machine, game-over, the debug editor, vanilla
page content (item/equipment/map/collection grids, cursor, equip animations,
Link preview), and the save-prompt transitions.

Guard every call with `SOH_MOD_API_HAS(api, RegisterPauseReplacement)`; on an
older host the service is absent and vanilla pause stays in charge.

## Registering

```c
static void OnOpen(PlayState* play) { /* reset your tab/view state */ }
static void OnClose(PlayState* play) { }
static bool OnUpdate(PlayState* play, Input* input) {
    if (CHECK_BTN_ALL(input->press.button, BTN_R)) {
        input->press.button &= ~BTN_R;
        /* switch tab */ return true;   // consumed: no START/B/OnKaleidoInput
    }
    return false;                      // vanilla START-close / B-save run
}
static void OnDraw(PlayState* play) {
    if (play->pauseCtx.state == 7) { DrawMySavePanel(play); return; }
    sApi->PauseDrawVanillaPage(play, SOH_PAUSE_PAGE_ITEMS);
    sApi->PauseDrawInfoPanel(play);
    DrawMyTabBar(play);                // 320x240 GBI overlay space
}

SOHModPauseReplacement pause = { sizeof(SOHModPauseReplacement) };
pause.key = "mymod.pause";             // stable, unique
pause.label = "My Pause";
pause.enabledCvar = "gMods.MyMod.Pause"; // player toggle; NULL = always on
pause.alsoEnabledCvar = "gMods.MyMod.Enabled"; // optional master toggle
pause.priority = 100;                  // highest enabled priority wins
pause.onOpen = OnOpen;
pause.onClose = OnClose;
pause.onUpdate = OnUpdate;
pause.onDraw = OnDraw;
pause.flags = SOH_PAUSE_REPLACEMENT_OWNS_SAVE_PANEL;
pause.enabledDefault = 1;      // on by default (see below)
pause.alsoEnabledDefault = 1;  // master toggle also on by default
sApi->RegisterPauseReplacement(&pause);
```

Semantics:

- `enabledDefault` / `alsoEnabledDefault` are the toggle values used while
  their CVars have never been set. A menu widget's `DefaultValue` only
  materialises once the menu is built, so a pause that is on by default
  must set these or the host reads the unset CVar as off and vanilla pause
  wins on fresh installs. Omitting them (older struct) means off.
- Tap zones are not part of the pause service: register a generic overlay
  (`RegisterOverlay`, see HOOKS.md) whose `onPointer` hit-tests your chrome
  in 320x240 units and queues the result for your `onUpdate` to apply on
  the game thread (`onPointer` may run on the platform UI thread). Gate it
  on a flag your `onOpen`/`onClose` set, and clear queued taps on both.
  Touches that hit a touch-control are owned by the touch controls and
  never reach overlays.
- The owner is **latched for the whole pause session** at `onOpen`. Toggling
  CVars mid-pause never swaps owners; the next pause picks the new winner.
- `onUpdate` runs in the interactive state (6, no equip/ocarina sub-state)
  and in the save-prompt choice phases (state 7). Returning `true` consumes
  the frame: START-close, B-save and `OnKaleidoInput` are skipped. Vanilla
  page-content input (cursor, equip buttons) is read by the page draw, so
  clear bits in `input->press.button` to block those.
- While a replacement is active the host suppresses vanilla page toggles
  (L/R/Z page cycling, layout-page cycling, debug editor entry). Your
  `onUpdate` owns L/R.
- `onDraw` replaces the rotating-cube pages and the info panel for states
  4–7 and 0x12 (opening, interactive, save prompt, closing). Game-over and
  the debug editor stay host-drawn. Cursor repeat gating still runs before
  `onDraw`, so holding the stick steps the vanilla cursor at vanilla speed.

## Services

| Service | What it does |
|---|---|
| `PauseSetPage(play, page)` / `PauseGetPage(play)` | Select a vanilla page instantly (tab switch): cursor, button status, name panel and HUD visibility follow. Interactive state only. Pages: `SOH_PAUSE_PAGE_ITEMS/MAP/COLLECTION/EQUIPMENT`. |
| `PauseDrawVanillaPage(play, page)` | Draw one vanilla page flat (front face, no cube), including its cursor and input handling. The page must be the selected page. |
| `PauseDrawVanillaMapPage(play, scale, transX, transY, drawPins, userData)` | Map page with your zoom/pan applied to the map content only (background fixed). `drawPins(play, dungeon, userData)` runs with the transformed matrix loaded, so pins drawn in map vertex space stick to the map. |
| `PauseDrawInfoPanel(play)` | The vanilla name/info panel. |
| `PauseEquipItem(play, button, item, slot)` | Commit an item equip to button 1–7 (C-Left/C-Down/C-Right/D-Up/D-Down/D-Left/D-Right) through the vanilla animation and hooks. |
| `PauseEquipEquipment(play, slot)` | Commit equipment grid cell 0–15 through the vanilla equipment draw (age rules, toggle-off, custom equipment). |
| `PauseClose(play)` | The START-close transition. |
| `PauseRequestSavePrompt(play)` | The B-button save-prompt transition. |
| `PauseSetHudOffset(dy, hideMask)` | Shift the item-button cluster down by `dy` (e.g. below a tab bar) and/or hide elements: `SOH_PAUSE_HUD_HIDE_C_BUTTONS`, `SOH_PAUSE_HUD_HIDE_RUPEES`. Applies only during your session; reset on close. |

## Save panel

With `SOH_PAUSE_REPLACEMENT_OWNS_SAVE_PANEL`, the host suppresses the Better
Save textbox while your session is in the save prompt (state 7) and your
`onDraw` draws the panel instead. Confirm through the host so the transitions
stay identical to Better Save / vanilla:

```c
SOHSavePromptState prompt = { sizeof(SOHSavePromptState) };
sApi->PauseGetSavePromptState(play, &prompt);
// prompt.phase: SOH_SAVE_PROMPT_ASK_SAVE (Yes/No),
//               SOH_SAVE_PROMPT_ASK_CONTINUE (Continue[/Restart]/Return to Spawn,
//                                             or vanilla "Saved!" with 1 choice),
//               SOH_SAVE_PROMPT_BUSY (opening/closing; choices not accepted)
// prompt.choiceCount, prompt.betterSave, prompt.dungeon
sApi->PauseSavePromptConfirm(play, choiceIndex); // false = not accepted yet
```

Do not confirm by injecting A into the textbox: a suppressed textbox never
reaches its choice state, so the prompt would deadlock. That is exactly what
`PauseSavePromptConfirm` exists to avoid.

Without a panel, the `OnSavePromptInput(play, phase, input, &choiceIndex)`
hook fires inside Better Save before the choice is read (phase 0 = save
question, 1 = continue question). Rewrite `*choiceIndex` to change what the
pressed advance button confirms — e.g. B = No / Continue. List it in
`ModGetRequirements` only if your mod cannot work without it; registering it
unconditionally is safe on hosts that have it.
