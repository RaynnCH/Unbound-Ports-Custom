#pragma once
// "Quest Log" in the style of the remake's Threads of Time: tells the player what to do next, based on the save file.
// Works from story progress only (quest items, equipment, event flags). Off in randomizer saves.

#ifdef __cplusplus
extern "C" {
#endif

// Draws the pause-screen panel and the objective toast. Call once per frame from the GUI pass (no ImGui::Begin needed).
void QuestLog_Draw(void);

// Journal open state, for the pause sidebar entry and the contextual touch Back button.
int QuestLog_IsOpen(void);
void QuestLog_OpenFromPause(void);
void QuestLog_Close(void);

// Menu helpers: current objective title / hint in the chosen language (empty when there is nothing to show).
const char* QuestLog_GetTitle(void);
const char* QuestLog_GetHint(void);

#ifdef __cplusplus
}
#endif
