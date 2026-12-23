# Languages: adding a selectable language

`RegisterLanguage` adds an entry to **Settings > General > Language** backed by a
message table in your mod. The game keeps running as a built-in language and only
the dialog table is swapped, so a translation can never break language-indexed
game data.

```c
static void RegisterIndonesian(const SOHModApi* api) {
    if (!SOH_MOD_API_HAS(api, RegisterLanguage)) {
        return; // older host: no language slot, stay silent or log
    }
    SOHModLanguage indonesian = { sizeof(SOHModLanguage) };
    indonesian.key = "ind";                 // permanent; used in asset paths
    indonesian.displayName = "Indonesian";  // the Settings combobox entry
    indonesian.baseLanguage = LANGUAGE_ENG; // LANGUAGE_ENG, GER or FRA
    indonesian.messageTable = "text/ind_message_data_static/ind_message_data_static";
    indonesian.wrapWidth = 285;             // reflow width, 0 = as written
    api->RegisterLanguage(&indonesian);
}
```

Call it from `ModInit`. Registration returns `false` when no table loads, and the
menu entry then stays hidden — a language is only ever offered when its text is
really there. Registering the same key with the same definition again is a no-op;
a different definition for an existing key is rejected. Keys are lowercase
`[a-z0-9_-]`, at most 16 characters, and the built-in names (`eng`, `ger`, `fra`,
`jpn`, `nes`, `staff`) are reserved.

## Where the text lives

Ship the binary table as an asset at the path you registered:

```
my_mod/assets/text/ind_message_data_static/ind_message_data_static
```

Two more sources layer on top of it, in this order:

1. `assets/text/<key>/messages.json` — a per-mod delta in the usual
   `{"messages": {"0x0001": {"text": "...", "box": 0, "ypos": 0}}}` shape.
   It applies **on top of** the binary table instead of replacing it, so another
   mod can translate its own new ids into your language without shipping the
   whole table.
2. `assets/override/text/<key>_message_data_static/*` — binary override files,
   the same mechanism the built-in languages use. (When `messageTable` points
   somewhere else, the override folder is that file's folder under `override/`.)

`messageTable` may be `NULL` if you ship only the JSON. At least one source must
load with at least one message.

Do **not** ship `text/eng/messages.json` to fake a translation: that replaces
English for everyone, is not selectable, and overwrites other mods' text.

## Fallback

Ids your table does not cover — other mods' text, new ids — fall back per id to
the base language's table, including that table's own mod overrides. The player
never sees a missing-message placeholder because a translation is incomplete.

If the player selected your language and later removes or disables your mod, the
stored setting resolves to English and the entry disappears; reinstalling the mod
restores the selection. The dynamic setting value is never written into a save
file (the base language is), and mods must never store or compare it: ask
`GetSelectedLanguageKey()` instead.

## Asking which language is selected

```c
const char* key = api->GetSelectedLanguageKey(); // "eng"/"ger"/"fra"/"jpn" or your key
bool indonesian = key != NULL && strcmp(key, "ind") == 0;
```

Use this for your own bilingual text (menus, journals, toasts) in a
"follow game language" mode. It returns `"eng"` when the stored setting names a
language that is not loaded.

## Reflow (`wrapWidth`)

A translation written for a wider text box than the renderer draws runs past the
right edge. With `wrapWidth > 0` the host reflows each message at load time so no
line is wider than that many font units: overflowing lines wrap at a space, the
remainder moves to the following line, and text that no longer fits the box moves
into a new box (keeping the active text colour). Text that already fits is left
byte-for-byte as written, and boxes using control codes whose layout cannot be
predicted (shifts, icons, …) are left untouched. `285` matches the standard
textbox; use `0` when your line breaks already fit.

## Limits

- `baseLanguage` is `LANGUAGE_ENG`, `LANGUAGE_GER` or `LANGUAGE_FRA`. Japanese
  runs a different textbox path and cannot be a base.
- Item/scene labels (`SetLabel`) and `RegisterMessage` texts still cover only the
  built-in languages; `SetLabel` with a dynamic language value is rejected
  rather than overwriting the English labels. Your own UI text should switch on
  `GetSelectedLanguageKey()`.
- Registration is a `ModInit`-time act: toggling a language on or off in your
  mod's menu applies from the next launch.
