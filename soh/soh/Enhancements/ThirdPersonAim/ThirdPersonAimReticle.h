#pragma once

// Third-person aiming reticle (slingshot, bow and hookshot).
// Drawn with ImGui's foreground draw list: creates no window, frame, title or button.
// Call once per frame, INSIDE an ImGui frame (e.g. in the DrawElement of an invisible window).

extern "C" {
// Defined in z_player.c: true while Link is aiming with third-person aim
// (and not while the game is paused).
unsigned char Player_IsThirdPersonAiming(void);
// Ammo the HUD would show for the weapon in hand (arrows, seeds, minigame shots), or -1 for none.
int Player_GetThirdPersonAimAmmo(void);
// Minigame counter shown under the ammo, or -1 for none. kind: 1 = gallery hits, 2 = horseback archery points.
int Player_GetThirdPersonAimScore(int* kind);
}

//   aiming:      the reticle should be visible now (fades in and out smoothly)
//   sizePercent: ring radius as % of screen height
//   opacity:     maximum opacity, from 0 to 1
//   ammo:        ammo next to the ring (-1 = do not show)
//   score:       minigame counter below the ammo (-1 = do not show)
//   scoreKind:   1 = hits in the Shooting Gallery, 2 = points in horseback archery
void ThirdPersonAimReticle_Draw(bool aiming, float sizePercent, float opacity, int ammo, int score, int scoreKind);
