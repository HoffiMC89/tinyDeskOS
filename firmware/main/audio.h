// Speaker only: short notification chimes through the ES8311 codec and the on-board amplifier.
// The microphone path is never configured.
#pragma once

void audio_start(void);       // device only; safe to skip (chimes are then dropped)
void audio_chime(int kind);   // note_kind_t; returns at once, plays in the background
