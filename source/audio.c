#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "asset.h"
#include "common.h"
#include "audio.h"
#include "scene.h"

static u8 *data;
static struct { u32 ofs, len; } *tab;
static u8 *pcm;
static int chEng = -1, chWind = -1, chRum = -1, chStall = -1, chGuns = -1, chRain = -1;
bool optMusic = true;

static void musicLoad(void);
static void musicCut(void);
static int sounding;                                        // music channels in use

bool audioInit(void)
{
    musicLoad();
    unsigned n;
    if (!(data = (u8 *)assetData("nitro:/sounds.bin", &n))) {
        FILE *f = assetOpen("nitro:/sounds.bin");
        if (!f) return false;
        fseek(f, 0, SEEK_END);
        n = ftell(f);
        rewind(f);
        data = memalign(32, n + 32);
        bool ok = data && fread(data, 1, n, f) == n;
        assetClose(f);
        if (!ok) return false;
    }
    DC_FlushRange(data, n);
    if (*(u32 *)data != SND_COUNT) return false;
    tab = (void *)(data + 4);
    pcm = data + 4 + SND_COUNT * 8;
    soundEnable();
    return true;
}

static int start(int id, int freq, int vol, bool loop)
{
    return soundPlaySample(pcm + tab[id].ofs, SoundFormat_8Bit, tab[id].len, freq, vol, 64, loop, 0);
}
static int rate(int id)                                     // gunfire is recorded at twice the rate of the rest
{
    return id == SND_GUNS || id == SND_STRIKE || id == SND_THUD || id >= SND_TAIL ? 22050 : 11025;
}
void audioPlay(int id, int vol) { if (pcm) start(id, rate(id), vol, false); }
void audioPlayAt(int id, int vol, int pitch, int pan)
{
    if (pcm && vol > 0) soundPlaySample(pcm + tab[id].ofs, SoundFormat_8Bit, tab[id].len, rate(id) * pitch / 100, CLAMP(vol, 1, 127), CLAMP(pan, 0, 127), false, 0);
}

void audioStop(void)
{
    if (chEng >= 0) soundKill(chEng);
    if (chWind >= 0) soundKill(chWind);
    if (chRum >= 0) soundKill(chRum);
    if (chStall >= 0) soundKill(chStall);
    if (chGuns >= 0) soundKill(chGuns);
    if (chRain >= 0) soundKill(chRain);
    chEng = chWind = chRum = chStall = chGuns = chRain = -1;
}

void audioGuns(bool on)
{
    if (!pcm || on == (chGuns >= 0)) return;
    if (on) chGuns = start(SND_GUNS, rate(SND_GUNS), 116, true);
    else { soundKill(chGuns); chGuns = -1; audioPlay(SND_TAIL, 104); }      // the last rounds, rolling away
}

void audioFlight(const Flight *f, float throttle, bool inside)
{
    const Aircraft *a = f->ac;
    if (!pcm || f->crash) return;                           // after a crash the caller stops the loops every frame: don't restart them
    if (sounding) musicCut();                               // no music in the air, not even the end of a fade
    if (a->jets) {                                          // the pitch follows the engines, not the lever: they take their time
        float n = CLAMP((f->rpm - a->rpmIdle) / (a->rpmMax - a->rpmIdle), 0, 1), hot = a->agile ? CLAMP((f->rpm - 86) / 14, 0, 1) : 0;
        if (chEng < 0) chEng = start(a->agile ? SND_BURNER : SND_JET, 8000, 0, true);
        int vol = (int)((22 + 46 * n + 26 * hot) * (inside ? a->agile ? 0.85f : 0.65f : 1.0f));
        if (f->fuel <= 0) vol = 0;
        if (chGuns >= 0) vol = vol * 5 / 8;
        soundSetFreq(chEng, (u16)(a->agile ? 10500 + 7500 * n : 8200 + 8800 * n));
        soundSetVolume(chEng, vol);
    } else if (!a->glider) {
        static const u8 snds[] = {0, SND_FLAT4, SND_RATTLE, SND_V12};
        static const float ks[] = {0, 4.27f, 2.84f, 6.83f};
        int snd = snds[a->engine];
        float k = ks[a->engine];
        if (chEng < 0) chEng = start(snd, 4000, 0, true);
        int vol = (int)((26 + 62 * throttle) * (inside ? 0.85f : 1.0f));
        if (f->fuel <= 0) vol = 0;
        if (chGuns >= 0) vol = vol * 5 / 8;                 // the guns drown it
        soundSetFreq(chEng, (u16)CLAMP(f->rpm * k, 700, 30000));
        soundSetVolume(chEng, vol);
    }
    if (chWind < 0) chWind = start(SND_WIND, 8000, 0, true);
    float w = f->ias / (a->vcruise * 1.3f);
    soundSetVolume(chWind, (int)CLAMP(w * w * (a->glider ? 80 : 46), 0, 110));
    soundSetFreq(chWind, (u16)(6000 + 7000 * CLAMP(w, 0, 1.6f)));
    if (chRum < 0) chRum = start(SND_RUMBLE, 8000, 0, true);
    float gs = fSqrt(f->v.x * f->v.x + f->v.z * f->v.z);
    soundSetVolume(chRum, f->onGround ? (int)CLAMP(gs * (f->surface == SURF_RUNWAY ? 1.4f : 3.0f), 0, 90) : 0);
    soundSetFreq(chRum, (u16)(5000 + CLAMP(gs, 0, 50) * 120));
    int wet = wx.w && wx.w->rain && f->y < wx.base ? (int)((inside ? 30 : 18) + CLAMP(f->ias * 0.3f, 0, 22)) : 0;
    if (chRain < 0 && wet) chRain = start(SND_RAIN, 11025, 0, true);
    if (chRain >= 0) soundSetVolume(chRain, wet);
    bool warn = f->stalled || (f->alpha > (a->clmax - a->cl0) / a->cla * 0.86f && !f->onGround && f->ias > 8);
    if (a->agile) warn = f->stalled;                        // its computers fly at the edge all day
    if (warn && chStall < 0 && !a->glider) chStall = start(SND_STALL, 11025, 60, true);
    if (!warn && chStall >= 0) { soundKill(chStall); chStall = -1; }
}

// ---------------------------------------------------------------- music: plays nitrofs/music.bin, which tools/assets/music.py writes
#define MCH 2                                               // libnds hands out channels from 0 up: the first two are left to sound effects
typedef struct { u32 ofs; u16 words, point, rate, ring; u8 attack, release; u16 breath; } MSample;     // ring: ticks a struck note lasts, 0 = loops
typedef struct { u32 ofs; u16 n, ticks, loops, bar; } MTrack;                                          // lengths in ticks (vblanks)
typedef struct { u16 t, dur; u8 smp, vol, pan, pad; } MNote;
typedef struct { bool on; u8 sent, release; s16 lev, step, top, fall; u16 left, ring; } Voice;         // levels are volume * 128
static u8 *mus;
static const MSample *mSmp;
static const MTrack *mTrk;
static Voice voice[16];
static int mWant = -1, mCur = -1, mLoop = MUS_TITLE;        // piece asked for, piece playing, last looping piece asked for
static int mPos, mNext, mBack, mBackPos;                    // tick and note number; where to pick up after optMusic was switched off
static u32 mClock;
int dbgMusic[2];                                            // read by the test harness: last / worst microseconds per call

static void musicLoad(void)
{
    FILE *f = assetOpen("nitro:/music.bin");
    if (!f) return;
    struct { char id[4]; u16 nSmp, nTrk; u32 size; } h;
    if (fread(&h, sizeof h, 1, f) == 1 && !memcmp(h.id, "MUS1", 4) && h.nTrk == MUS_COUNT && (mus = memalign(32, h.size + 32))) {
        rewind(f);
        if (fread(mus, 1, h.size, f) != h.size) { free(mus); mus = NULL; }
        else DC_FlushRange(mus, h.size);
        mSmp = (void *)(mus + sizeof h);
        mTrk = (void *)(mSmp + h.nSmp);
    }
    assetClose(f);
}

static void release(int ticks)                              // let everything that is sounding die away
{
    for (int i = MCH; i < 16; i++) if (voice[i].on) { voice[i].left = 0; voice[i].step = -(voice[i].lev / ticks) - 1; }
}

static void strike(const MNote *e, int dur)
{
    const MSample *s = &mSmp[e->smp];
    int c = MCH, low = 1 << 30;
    for (int i = 15; i >= MCH; i--) {                       // a free channel, or else the quietest voice that is not just starting
        const Voice *v = &voice[i];
        int l = !v->on ? -1 : v->step > 0 ? v->lev + 32768 : v->lev;
        if (l < low) { low = l; c = i; }
    }
    Voice *v = &voice[c];
    int top = e->vol << 7, fall = s->breath ? -(top / s->breath) : 0;
    *v = (Voice){.on = true, .release = s->release, .lev = s->attack ? 0 : top, .step = s->attack ? top / s->attack : fall,
                 .top = top, .fall = fall, .left = dur, .ring = s->ring};
    v->sent = v->lev >> 7;
    soundKill(c);                                           // the hardware ignores a start on a channel that is still running
    soundPlaySampleChannel(c, mus + s->ofs, SoundFormat_ADPCM, s->words * 4, s->rate, v->sent, e->pan, !s->ring, s->point);
}

static void begin(int track, int pos)
{
    const MNote *e = (void *)(mus + mTrk[track].ofs);
    release(24);
    mCur = track;
    mPos = pos;
    for (mNext = 0; mNext < mTrk[track].n && e[mNext].t < pos; mNext++) {   // starting part-way in: pick up the held notes
        int left = e[mNext].t + e[mNext].dur - pos;
        if (left > 0 && !mSmp[e[mNext].smp].ring) strike(&e[mNext], left);
    }
}

static void step(int late)                                  // one tick; late = ticks still to catch up after this one
{
    for (int i = MCH; i < 16; i++) {
        Voice *v = &voice[i];
        if (!v->on) continue;
        if (v->ring && !--v->ring) { v->on = false; continue; }             // the sample has run out by itself
        if (v->left && !--v->left) v->step = -(v->lev / v->release) - 1;
        v->lev += v->step;
        if (v->lev <= 0 && v->step < 0) { v->on = false; soundKill(i); continue; }
        if (v->step > 0 && v->lev >= v->top) { v->lev = v->top; v->step = v->fall; }
    }
    if (mWant >= 0 && mWant != mCur && (mCur < 0 || !mTrk[mCur].loops || !mTrk[mWant].loops || mPos % mTrk[mCur].bar == 0)) begin(mWant, 0);
    if (mCur < 0) return;
    const MTrack *k = &mTrk[mCur];
    for (const MNote *e = (const MNote *)(mus + k->ofs) + mNext; mNext < k->n && e->t <= mPos; e++, mNext++)
        if (late < 8 || !mSmp[e->smp].ring) strike(e, e->dur);              // a struck note that is long overdue is better left out
    if (++mPos >= k->ticks) {
        mPos = mNext = 0;
        if (!k->loops) { mCur = mWant = -1; release(110); }
    }
}

void musicPlay(int track)                                   // two looping pieces change over on the next bar line, anything else at once
{
    if (!mus) return;
    if (mTrk[track].loops) mLoop = track;
    else if (!optMusic) return;
    mWant = track;
}
void musicStart(void) { musicPlay(mLoop); }
void musicStop(void)
{
    mWant = mCur = -1;
    mBack = 0;
    release(14);
}
static void musicCut(void)
{
    for (int i = MCH; i < 16; i++) if (voice[i].on) { soundKill(i); voice[i].on = false; }
    mWant = mCur = -1;
    mBack = sounding = 0;
}
void musicTick(void)
{
    u32 t = cpuGetTiming(), n = g_vblanks - mClock;
    mClock = g_vblanks;
    if (!mus || !n || (mWant < 0 && !sounding)) return;
    if (n > 60) n = 1;                                      // the game has been away: carry on from where the music was
    if (!optMusic && mCur >= 0) {                           // switched off: remember the start of the phrase
        mBack = mCur + 1;
        mBackPos = mPos - mPos % (4 * mTrk[mCur].bar);
        mCur = -1;
        release(3);
    } else if (optMusic && mCur < 0 && mBack) {             // and on again
        if (mWant == mBack - 1) begin(mWant, mBackPos);
        mBack = 0;
    }
    int want = mWant;
    if (!optMusic) mWant = -1;
    while (n--) step(n);
    if (!optMusic) mWant = want;
    sounding = 0;
    for (int i = MCH; i < 16; i++) {
        Voice *v = &voice[i];
        if (!v->on) continue;
        sounding++;
        if (v->lev >> 7 != v->sent) soundSetVolume(i, v->sent = v->lev >> 7);
    }
    dbgMusic[0] = (cpuGetTiming() - t) >> 5;
    if (dbgMusic[0] > dbgMusic[1]) dbgMusic[1] = dbgMusic[0];
}
