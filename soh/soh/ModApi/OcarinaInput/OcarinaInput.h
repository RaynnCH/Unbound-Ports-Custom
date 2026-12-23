#ifndef SOH_MOD_API_OCARINA_INPUT_H
#define SOH_MOD_API_OCARINA_INPUT_H

#include <stdbool.h>
#include <stdint.h>

// Generic alternative ocarina input for mods (microphone, MIDI, ...).
// The two hooks below are declared in GameInteractor_HookTable.h with
// primitive arguments only: that table is included inside a class body and
// inside function bodies, so it cannot carry new struct types. This header
// is the documented contract; mods register by name and guard with
// HasHook() so they still load on a host without these hooks.
//
// OnOcarinaResolveInput(PlayState* play, int8_t controllerNote,
//                       int8_t* note, bool* practice, bool* muteEcho,
//                       bool* lenient)
//   Called from AudioOcarina_PlayControllerInput after the controller note
//   is decided and before sharp/flat bend is applied, on every frame the
//   ocarina reads input. Notes are 0..4 (D4, F4, A4, B4, D5), -1 = none.
//   controllerNote is the note the pad/touch already produced (read-only
//   information); *note starts at -1 and a subscriber may offer an
//   alternative note. The host only enters the alternative note when the
//   controller produced none, and it still applies the per-note
//   VB_HAVE_OCARINA_NOTE_* checks, sharp/flat and staff handling itself.
//   practice=true: the note is heard (the mod may glow its UI) but never
//   entered, so calibration cannot trigger a song.
//   muteEcho=true: the game's own ocarina sound is not played for an
//   entered alternative note (speaker feedback into a microphone).
//   lenient=true: an entered alternative note may take part in the
//   forgiving song match below. Subscribers run in registration order;
//   the last writer of *note wins, so cooperating mods should only write
//   while *note is still -1.
//
// OnOcarinaResolveSongMatch(PlayState* play, const uint8_t* notes,
//                           uint8_t count, uint16_t availableSongFlags,
//                           uint8_t firstSong, uint8_t lastSong,
//                           int8_t* songIndex)
//   Called from AudioOcarina_CheckSongsWithoutMusicStaff after the exact
//   match failed, only when the most recently entered note was an
//   alternative note offered with lenient=true. notes are the last
//   `count` (<= 8) entered pitches, oldest first, as OCARINA_PITCH_*
//   values (OCARINA_PITCH_NONE for a bent note). *songIndex starts at -1;
//   a subscriber may propose a song in [firstSong, lastSong) whose bit is
//   set in availableSongFlags. The host validates the proposal and is the
//   only writer of the played-song state. The matching algorithm (edit
//   distance, uniqueness, last-note rule, ...) belongs to the mod; song
//   definitions are readable from the exported gOcarinaSongButtons.

#endif
