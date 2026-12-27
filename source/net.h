// Local wireless between two to four consoles.  One is the host; the others hear it and it hears them.
//
// The host calls about thirty times a second, and every console that hears it answers at once (the hardware sees to that).  Each of
// those packets carries the sender's latest state, supplied by mp.c, so a lost one does not matter.  Events (a message, a hit) do
// matter: they are numbered, and repeated until the other side has confirmed them.
#pragma once
#include "common.h"

#define NET_PLAYERS 4
enum { NET_OFF, NET_SCAN, NET_JOIN, NET_CLIENT, NET_HOST, NET_LOST };       // NET_LOST: could not join, or the link broke
extern int netState;
extern int netMe;                       // our number: 0 for the host, 1..3 for the others, -1 until the host has told us
extern u8 netMask;                      // who is there, one bit each
extern int netQuiet;                    // screen refreshes since we last heard the host (or, as the host, whoever has been silent longest)

typedef struct { u8 type, who, a, b; s16 x, z; } NetEvent;      // who: the player (or, from the host, the CPU pilot) it is about
bool netSend(u8 type, u8 who, u8 a, u8 b, s16 x, s16 z);        // to everybody else; false if too many are still on their way
bool netNext(NetEvent *e);                                      // the next one from anybody else, in order
enum { EV_JOINED = 1, EV_LEFT, EV_GAME };                       // the link's own; the game's start at EV_GAME

typedef struct { char name[12]; u8 players, max, bars; bool open, same; } NetGame;     // same: runs the same version of this game
bool netOpen(bool host);                // false: not enough memory
void netClose(void);
int netGames(NetGame *g, int max);      // while scanning
bool netJoin(int i);                    // one of those

// supplied by mp.c: the state that goes with every packet
#define NET_BODY_HOST 200
#define NET_BODY_CLIENT 64
int mpWrite(u8 *b);                     // returns its length
void mpRead(int from, const u8 *b, int n);
