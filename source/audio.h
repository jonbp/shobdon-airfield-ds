#pragma once
#include "flight.h"
enum { SND_FLAT4, SND_RATTLE, SND_V12, SND_WIND, SND_RUMBLE, SND_CHIRP, SND_CRASH, SND_STALL, SND_TICK, SND_CHIME, SND_MOTOR,
       SND_GUNS, SND_STRIKE, SND_BOOM, SND_THUD, SND_RAIN, SND_TAIL, SND_PASS, SND_FOEGUNS, SND_RADIO, SND_SHUTTER, SND_JET, SND_BURNER, SND_COUNT };
bool audioInit(void);
void audioPlay(int id, int vol);
void audioPlayAt(int id, int vol, int pitch, int pan);              // pitch 100 = as recorded; pan 0 left .. 64 middle .. 127 right
void audioFlight(const Flight *f, float throttle, bool inside);     // per-frame engine / wind update
void audioGuns(bool on);                                            // our own guns: sounds for as long as it is on
void audioStop(void);                                               // stop the looping flight sounds
enum { MUS_TITLE, MUS_MENU, MUS_GOOD, MUS_POOR, MUS_COUNT };        // the first two loop; the others are short cues for the result page
void musicPlay(int track);
void musicStart(void);                                              // the last looping piece again
void musicStop(void);                                               // fades out over a few ticks of musicTick
void musicTick(void);                                               // often, from the main loop (never from an interrupt); keeps time by g_vblanks
extern bool audioMuted;                                             // no new sounds (the scenes on the title screen)
extern bool optMusic;                                               // may change at any time: off silences the music, on takes it up again
