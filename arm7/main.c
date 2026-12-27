// SPDX-License-Identifier: Zlib
//
// Copyright (C) 2005 Michael Noland (joat)
// Copyright (C) 2005 Jason Rogers (Dovoto)
// Copyright (C) 2005-2015 Dave Murphy (WinterMute)
// Copyright (C) 2023 Antonio Niño Díaz
//
// The program of the second processor: the standard one of BlocksDS (sys/arm7/main_core, with DSWifi), altered for this game.
// The differences are stayAwake() and how the program is left.
#include <nds.h>
#include <dswifi7.h>

// Leaving the game: the power button of a DSi, or L+R+START+SELECT.  The standard program returns from main(), and the library then switches the
// interrupts of this processor off and waits for ever.  But the launcher's code on the ARM9 needs an answer from here before it can start
// (2.1.0): the whole console hangs.  So the ARM9 is asked to go (goHome() in source/main.c), once a second, and this program carries on.
static volatile bool leave;
static void powerButton(void) { leave = true; }

// The wireless goes to sleep 65536 ms after the last beacon interrupt, and in melonDS (1.1) a console that has joined another gets none.
// There it can also happen while joining: melonDS adds 10 to the same counter, which may be about to overflow.  Bit 1 of W_POWER_TX
// ("auto sleep off") prevents both.  DSWifi clears it whenever it changes its mode, so it is set again in every frame.
#define W_POWER_TX (*(vu16 *)0x04808038)
static void stayAwake(void) { if (REG_POWERCNT & POWER_WIFI) W_POWER_TX |= 2; }

static void vblank(void)
{
    inputGetAndSend();
    stayAwake();
}

int main(void)
{
    enableSound();
    readUserSettings();
    ledBlink(0);
    touchInit();
    irqInit();
    fifoInit();
    systemCounterSetup();
    installWifiFIFO();
    installSoundFIFO();
    installSystemFIFO();
    if (isDSiMode()) installCameraFIFO();
    setPowerButtonCB(powerButton);
    initClockIRQSystemTask();
    irqSet(IRQ_VBLANK, vblank);
    irqEnable(IRQ_VBLANK);
    for (int asked = 0, wait = 0;;) {
        const u16 all = KEY_SELECT | KEY_START | KEY_L | KEY_R;
        if (!(REG_KEYINPUT & all)) leave = true;
        if (leave && --wait < 0) { fifoSendValue32(FIFO_USER_01, ++asked); wait = 60; }
        cothread_yield_irq(IRQ_VBLANK);
    }
}
