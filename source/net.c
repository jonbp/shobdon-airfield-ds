// The wireless link: see net.h.
#include <dswifi9.h>
#include <nds/cothread.h>
#include <stdlib.h>
#include <string.h>
#include "net.h"

#define VERSION 2                                           // of the packets, mp.c's included: change it whenever they do
#define GAME_ID (0x53484200u | VERSION)                     // "SHB"
#define MAGIC (0xA0 | VERSION)
int netState, netMe = -1;
u8 netMask;
int netQuiet;

typedef struct { u8 magic, mask, ack[NET_PLAYERS - 1], base, n, body; u16 token[NET_PLAYERS - 1]; } HostHead;
typedef struct { u8 magic, ack, base, n, body, synced; u16 token; } ClientHead;       // synced: `ack` means something
#define HOST_EV 6                                           // events in one packet at most
#define CLIENT_EV 4
#define HOST_MAX (sizeof(HostHead) + HOST_EV * sizeof(NetEvent) + NET_BODY_HOST)
#define CLIENT_MAX (sizeof(ClientHead) + CLIENT_EV * sizeof(NetEvent) + NET_BODY_CLIENT)
_Static_assert(HOST_MAX <= 276 && CLIENT_MAX <= 227, "the most the library sends");

typedef struct { volatile u16 len; u8 from; u8 data[HOST_MAX] ALIGN(4); } Packet;
#define NPACKET 8
#define NLOG 32
static struct Link {                                        // only while the link is open
    Packet in[NPACKET];
    NetEvent log[NLOG], inbox[NLOG];                        // sent and not yet confirmed; received and not yet read
    u32 heard[NET_PLAYERS];
    u8 tx[HOST_MAX] ALIGN(4);
    u16 token[NET_PLAYERS];                                 // tells a console that comes back from the one that left
    u8 seen[NET_PLAYERS], want[NET_PLAYERS];                // per console: how many of our events it has, how many of its events we have (modulo 256)
    u8 head, tail;                                          // our events: number of the next one, and of the oldest that is not confirmed
    u8 inHead, inTail;
    volatile u8 pHead;
    u8 pTail;
    bool synced;                                            // a client that has heard its host
    volatile bool quit, running;
    u32 sent, since;
} *L;

// ---------------------------------------------------------------- receiving: these may run at any moment, so they only put the packet aside
static void keep(int from, int base, int len)
{
    struct Link *l = L;
    if (!l || len < (int)sizeof(ClientHead) || (u8)(l->pHead - l->pTail) >= NPACKET) return;
    Packet *p = &l->in[l->pHead % NPACKET];
    if (len > (int)HOST_MAX) len = HOST_MAX;
    Wifi_RxRawReadPacket(base, len, p->data);
    p->from = from;
    p->len = len;
    l->pHead++;
}
static void fromHost(Wifi_MPPacketType type, int base, int len) { if (type == WIFI_MPTYPE_CMD) keep(0, base, len); }
static void fromClient(Wifi_MPPacketType type, int aid, int base, int len) { if (type == WIFI_MPTYPE_REPLY && aid > 0 && aid < NET_PLAYERS) keep(aid, base, len); }

// ---------------------------------------------------------------- events
static bool deliver(const NetEvent *e)
{
    if ((u8)(L->inHead - L->inTail) >= NLOG) return false;
    L->inbox[L->inHead++ % NLOG] = *e;
    return true;
}
static bool record(const NetEvent *e)
{
    if ((u8)(L->head - L->tail) >= NLOG) return false;
    L->log[L->head++ % NLOG] = *e;
    return true;
}
bool netSend(u8 type, u8 who, u8 a, u8 b, s16 x, s16 z)
{
    const NetEvent e = {type, who, a, b, x, z};
    if (!L || (netState != NET_HOST && netState != NET_CLIENT)) return false;
    if (netState == NET_HOST && !(netMask & ~1)) return true;       // nobody to tell
    return record(&e);
}
bool netNext(NetEvent *e)
{
    if (!L || L->inHead == L->inTail) return false;
    *e = L->inbox[L->inTail++ % NLOG];
    return true;
}
static int copyLog(u8 *to, int max)                         // the oldest that are not confirmed
{
    int n = (u8)(L->head - L->tail);
    if (n > max) n = max;
    for (int i = 0; i < n; i++) memcpy(to + i * sizeof(NetEvent), &L->log[(u8)(L->tail + i) % NLOG], sizeof(NetEvent));
    return n;
}

// ---------------------------------------------------------------- the host's side
static void gone(int i)
{
    netMask &= ~(1 << i);
    L->token[i] = 0;
    const NetEvent e = {EV_LEFT, i, 0, 0, 0, 0};
    deliver(&e); record(&e);
}

static void hostRead(const Packet *p)
{
    const ClientHead *h = (const ClientHead *)p->data;
    int i = p->from, need = sizeof *h + h->n * sizeof(NetEvent) + h->body;
    if (h->magic != MAGIC || !h->token || h->n > CLIENT_EV || need > p->len) return;
    if (L->token[i] != h->token) {                          // somebody new
        if (L->token[i]) gone(i);
        L->token[i] = h->token;
        L->seen[i] = L->head;
        L->want[i] = h->base;
        netMask |= 1 << i;
        const NetEvent e = {EV_JOINED, i, 0, 0, 0, 0};
        deliver(&e); record(&e);
    } else if (h->synced) {
        u8 more = h->ack - L->seen[i];
        if (more <= (u8)(L->head - L->seen[i])) L->seen[i] = h->ack;
    }
    L->heard[i] = g_vblanks;
    const u8 *q = p->data + sizeof *h;
    for (int k = 0; k < h->n; k++, q += sizeof(NetEvent)) {
        if ((u8)(h->base + k) != L->want[i]) continue;
        NetEvent e;
        memcpy(&e, q, sizeof e);
        e.who = i;
        if (e.type < EV_GAME) { L->want[i]++; continue; }
        if ((u8)(L->inHead - L->inTail) >= NLOG || (u8)(L->head - L->tail) >= NLOG) break;      // no room: it will come again
        deliver(&e); record(&e);                            // and on to the others
        L->want[i]++;
    }
    mpRead(i, p->data + sizeof *h + h->n * sizeof(NetEvent), h->body);
}

static void hostTick(void)
{
    u16 there = Wifi_MultiplayerGetClientMask();
    netQuiet = 0;
    for (int i = 1; i < NET_PLAYERS; i++) {
        if (!L->token[i]) continue;
        if ((int)(g_vblanks - L->heard[i]) > netQuiet) netQuiet = g_vblanks - L->heard[i];
        if (!(there >> i & 1)) gone(i);
        else if (g_vblanks - L->heard[i] > 300) { Wifi_MultiplayerKickClientByAID(i); gone(i); }       // five seconds without a word
    }
    u8 old = L->head;                                       // forget what everybody has confirmed
    for (int i = 1; i < NET_PLAYERS; i++) if (L->token[i] && (u8)(L->head - L->seen[i]) > (u8)(L->head - old)) old = L->seen[i];
    L->tail = old;
    if (g_vblanks - L->sent < 2 || !(there & ~1)) return;       // (nobody to call: leave the air free for those who want to join)
    L->sent = g_vblanks;
    HostHead *h = (HostHead *)L->tx;
    h->magic = MAGIC; h->mask = netMask; h->base = L->tail;
    for (int i = 1; i < NET_PLAYERS; i++) h->ack[i - 1] = L->want[i], h->token[i - 1] = L->token[i];
    h->n = copyLog(L->tx + sizeof *h, HOST_EV);
    u8 *b = L->tx + sizeof *h + h->n * sizeof(NetEvent);
    h->body = mpWrite(b);
    Wifi_MultiplayerHostCmdTxFrame(L->tx, b + h->body - L->tx);
}

// ---------------------------------------------------------------- the others'
static void clientRead(const Packet *p)
{
    const HostHead *h = (const HostHead *)p->data;
    int need = sizeof *h + h->n * sizeof(NetEvent) + h->body;
    if (p->len < (int)sizeof *h || h->magic != MAGIC || h->n > HOST_EV || need > p->len) return;
    L->heard[0] = g_vblanks;
    int me = -1;
    for (int i = 1; i < NET_PLAYERS; i++) if (h->token[i - 1] == L->token[0]) me = i;
    if (me < 0) {
        if (netMe > 0) netState = NET_LOST;                 // it has given us up
        return;
    }
    if (!L->synced) { L->synced = true; L->want[0] = h->base + h->n; L->tail = L->head = h->ack[me - 1]; }      // what happened before is none of our business
    netMe = me;
    netMask = h->mask;
    u8 more = h->ack[me - 1] - L->tail;
    if (more <= (u8)(L->head - L->tail)) L->tail += more;
    const u8 *q = p->data + sizeof *h;
    for (int k = 0; k < h->n; k++, q += sizeof(NetEvent)) {
        if ((u8)(h->base + k) != L->want[0]) continue;
        NetEvent e;
        memcpy(&e, q, sizeof e);
        if (e.who != me && !deliver(&e)) break;             // (our own come back to us as well)
        L->want[0]++;
    }
    mpRead(0, p->data + sizeof *h + h->n * sizeof(NetEvent), h->body);
}

static void clientTick(void)
{
    if (netState == NET_JOIN) {
        int s = Wifi_AssocStatus();
        if (s == ASSOCSTATUS_ASSOCIATED) { netState = NET_CLIENT; L->heard[0] = g_vblanks; }
        else if (g_vblanks - L->since > 600) netState = NET_LOST;
        if (netState != NET_CLIENT) return;
    }
    netQuiet = g_vblanks - L->heard[0];
    if (netQuiet > 300 || Wifi_AssocStatus() != ASSOCSTATUS_ASSOCIATED) { netState = NET_LOST; return; }
    ClientHead *h = (ClientHead *)L->tx;
    h->magic = MAGIC; h->ack = L->want[0]; h->base = L->tail; h->token = L->token[0]; h->synced = L->synced;
    h->n = L->synced ? copyLog(L->tx + sizeof *h, CLIENT_EV) : 0;
    u8 *b = L->tx + sizeof *h + h->n * sizeof(NetEvent);
    h->body = mpWrite(b);
    Wifi_MultiplayerClientReplyTxFrame(L->tx, b + h->body - L->tx);       // waits in the hardware until the host calls
}

static int linkMain(void *arg)
{
    (void)arg;
    while (!L->quit) {
        cothread_yield_irq(IRQ_VBLANK);
        while (L->pTail != L->pHead) {
            const Packet *p = &L->in[L->pTail % NPACKET];
            if (netState == NET_HOST) hostRead(p); else if (netState == NET_CLIENT) clientRead(p);
            L->pTail++;
        }
        if (netState == NET_HOST) hostTick(); else if (netState == NET_JOIN || netState == NET_CLIENT) clientTick();
    }
    L->running = false;
    return 0;
}

// ---------------------------------------------------------------- opening and closing
static void frames(int n) { while (n--) cothread_yield_irq(IRQ_VBLANK); }

bool netOpen(bool host)
{
    netClose();
    L = calloc(1, sizeof *L);
    if (!L) return false;
    if (!Wifi_InitDefault(INIT_ONLY | WIFI_LOCAL_ONLY)) { free(L); L = NULL; return false; }
    u8 mac[6] = {0};
    Wifi_GetData(WIFIGETDATA_MACADDRESS, sizeof mac, mac);
    L->token[0] = (u16)((mac[3] ^ mac[1]) << 8 ^ mac[4] << 4 ^ mac[5] ^ g_vblanks * 7919u) | 1;
    if (host) { Wifi_MultiplayerFromClientSetPacketHandler(fromClient); Wifi_MultiplayerHostMode(NET_PLAYERS - 1, HOST_MAX, CLIENT_MAX); }
    else { Wifi_MultiplayerFromHostSetPacketHandler(fromHost); Wifi_MultiplayerClientMode(CLIENT_MAX); }
    for (int i = 0; i < 120 && !Wifi_LibraryModeReady(); i++) frames(1);
    if (host) {
        static const u8 channel[3] = {1, 7, 13};
        Wifi_SetChannel(channel[g_vblanks % 3]);
        Wifi_MultiplayerAllowNewClients(true);
        Wifi_BeaconStart("Shobdon", GAME_ID);
        netState = NET_HOST; netMe = 0; netMask = 1;
        L->synced = true;
    } else {
        Wifi_ScanMode();
        netState = NET_SCAN; netMe = -1; netMask = 0;
    }
    L->running = true;
    if (cothread_create_priority(linkMain, NULL, 6144, 1, COTHREAD_DETACHED) <= 0) { L->running = false; netClose(); return false; }
    return true;
}

void netClose(void)
{
    if (!L) return;
    L->quit = true;
    while (L->running) frames(1);
    if (netState == NET_CLIENT || netState == NET_JOIN) Wifi_DisconnectAP();
    Wifi_IdleMode();
    frames(4);
    Wifi_DisableWifi();
    frames(4);
    Wifi_Deinit();
    netState = NET_OFF; netMe = -1; netMask = 0;
    struct Link *l = L;
    L = NULL;
    free(l);
}

int netGames(NetGame *g, int max)
{
    int n = 0;
    if (netState != NET_SCAN) return 0;
    for (int i = 0; i < Wifi_GetNumAP() && n < max; i++) {
        Wifi_AccessPoint ap;
        if (Wifi_GetAPData(i, &ap) != WIFI_RETURN_OK || (ap.nintendo.game_id & 0xFFFFFF00u) != (GAME_ID & 0xFFFFFF00u)) continue;
        NetGame *q = &g[n++];
        memset(q, 0, sizeof *q);
        const u8 *name = (const u8 *)ap.nintendo.name;      // the owner's name from the settings of the console, 16 bits a letter
        for (int k = 0; k < ap.nintendo.name_len && k < 10; k++) q->name[k] = name[k * 2 + 1] || name[k * 2] < 32 || name[k * 2] > 126 || name[k * 2] == '*' ? '?' : name[k * 2];
        q->players = ap.nintendo.players_current; q->max = ap.nintendo.players_max;
        q->open = ap.nintendo.allows_connections && q->players < q->max;
        q->same = ap.nintendo.game_id == GAME_ID;
        q->bars = ap.rssi < 0 ? (ap.rssi > -60 ? 3 : ap.rssi > -78 ? 2 : 1) : ap.rssi > 60 ? 3 : ap.rssi > 25 ? 2 : 1;
    }
    return n;
}

bool netJoin(int want)
{
    if (netState != NET_SCAN) return false;
    for (int i = 0; i < Wifi_GetNumAP(); i++) {
        Wifi_AccessPoint ap;
        if (Wifi_GetAPData(i, &ap) != WIFI_RETURN_OK || (ap.nintendo.game_id & 0xFFFFFF00u) != (GAME_ID & 0xFFFFFF00u) || want--) continue;
        L->since = g_vblanks;
        L->synced = false;
        netState = Wifi_ConnectOpenAP(&ap) ? NET_LOST : NET_JOIN;
        return netState == NET_JOIN;
    }
    return false;
}
