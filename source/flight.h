// Flight dynamics: portable C (no libnds) so it can also be tested on the host.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct { float x, y, z; } fvec;

typedef struct {
    const char *name, *role, *difficulty;
    const char *blurb;
    uint8_t stars;              // 1 easy .. 5 expert
    uint8_t asi;                // gauge face: 0 = 120 kt, 1 = 200 kt, 2 = 400 kt, 3 = 800 kt
    uint8_t cockpit;            // overlay index
    uint8_t retract, tailwheel, glider;
    uint8_t flapSteps;
    // geometry / mass
    float mass, S, span, chord;
    float ix, iy, iz;           // moments of inertia (roll, pitch, yaw)
    // lift / drag
    float cl0, cla, clmax, cd0, k, clFlap, cdFlap, cdGear, cdBrake;
    // stability and control (per rad, per unit stick)
    float cma, cmq, cmde, clp, clda, clbeta, cnbeta, cnr, cndr, cnda, cyb;
    // propulsion
    float power, tstatic, eta, rpmIdle, rpmMax, torque, slip;
    // limits
    float vne, gpos, gneg, vs1, vs0, vcruise, vapp, vrot;   // m/s and g
    // gear: contact points in body axes (forward, right, up), metres
    fvec gear[3];
    float sinkLimit;            // m/s survivable
    float eyeF, eyeU;           // pilot's eye
    float assist;               // built-in stability help 0..1
    uint8_t group, engine;      // shelf in the hangar; kind of engine (ENG_)
    float len;                  // nose to tail, m
    // jets only.  Their rpm is a percentage, and `eta` is the share of the thrust lost by the speed of sound.
    uint8_t jets;               // how many engines
    uint8_t agile;              // a fighter: steep turns even on Easy, and computers that guard against stalling and pulling too hard
    float noseF, belly, sweep;  // nose ahead of the CG and belly under it, m; tangent of the wing's sweep
    float spool;                // how fast the engines answer, full range per second
    float mdd, wave;            // Mach number at which the drag rises, and the most it adds
    float stop;                 // extra drag while braking on the ground: spoilers and reversers, or a parachute
    float damp;                 // extra damping for Easy: big aircraft are slow to answer
    float runway;               // tarmac it needs, m
    const char *base;           // code of the airfield it moves to when the chosen one is too short
    // propellers and guns
    uint8_t blades;             // of each propeller
    float propX;                // twins: how far out the engines are, m
    float guns;                 // fighters: how far out the guns are, m
    uint8_t punch;              // and what each of their hits is worth
    // Realistic only
    float rollRate, rollV;      // the fastest it rolls, deg/s, and the speed from which that is so, m/s
    uint8_t fbw;                // fly-by-wire: the stick asks for a load factor and a rate of roll, and nobody has to trim
} Aircraft;

enum { GROUP_LIGHT, GROUP_CLASSIC, GROUP_JET, NUM_GROUP };
enum { ENG_NONE, ENG_FLAT4, ENG_RATTLE, ENG_V12, ENG_JET };
enum { AC_C42, AC_CESSNA, AC_WARRIOR, AC_GLIDER, AC_CHIPMUNK, AC_PITTS, AC_SPITFIRE, AC_CITATION, AC_146, AC_A320, AC_747, AC_TYPHOON, AC_TWIN, AC_MUSTANG, AC_MOSQUITO, NUM_AIRCRAFT };
extern const Aircraft aircraft[NUM_AIRCRAFT];

enum { STUNT_NONE, STUNT_ON, STUNT_LOW };
enum { SURF_GRASS, SURF_RUNWAY, SURF_WATER };
enum { CRASH_NONE, CRASH_SINK, CRASH_WING, CRASH_NOSE, CRASH_TERRAIN, CRASH_WATER, CRASH_OBSTACLE, CRASH_OVERSTRESS, CRASH_SHOT, CRASH_TRAFFIC };

typedef struct {                // inputs, all smoothed by the caller
    float pitch, roll, yaw;     // -1..1 (pitch + = nose up, roll + = right, yaw + = right)
    float throttle;             // 0..1
    int flaps;                  // notch
    bool gearDown, brake, airbrake;
    bool wet;                   // a wet runway: the brakes bite less
    int assist;                 // 0 off, 1 light, 2 full
    bool fight;                 // dogfight: the assistance allows steep banks and pulls the aircraft round hard
    bool stunt;                 // Easy: rolls and loops, for as long as this is held
} Controls;

typedef struct {
    const Aircraft *ac;
    double x, y, z;             // metres: east, up, south (CG)
    fvec fwd, right, up;        // body axes in world space
    fvec v;                     // world velocity
    float p, q, r;              // body rates rad/s: roll right, pitch up, yaw right
    // environment
    fvec wind;                  // air mass velocity (world)
    float gustP, gustQ, lift;   // turbulence roll/pitch disturbance, vertical air (thermal/ridge)
    float groundY;
    fvec groundN;
    int surface;
    // outputs
    float tas, ias, alpha, beta, g, vs, rpm, thrust, agl;
    float flapPos, gearPos, trim;
    bool onGround, stalled, wheel[3];
    float touchSink;            // sink rate at the most recent touchdown
    bool touched;               // set at touchdown, cleared by the caller
    int crash;
    bool winch;                 // attached to the launch cable
    fvec winchPos;
    float fuel;
    float hold, easyI;          // Easy handling: held pitch attitude and its integrator
    float mach;                 // jets only
    float neutral;              // angle of attack it settles at with the stick let go: the trim
    float rig;                  // propeller pull that the fixed tabs take out in the cruise
    uint8_t stunt;              // Easy: rolling or looping, or on the way back to level flight
    bool dead;                  // the engine has failed, or all of them have
    float load;                 // what hangs under the wings, kg
} Flight;

static inline bool engineOff(const Flight *f) { return !f->ac->glider && (f->dead || f->fuel <= 0); }      // no longer any help, whatever the lever says

void flightInit(Flight *f, const Aircraft *ac, double x, double y, double z, float heading, float speed, bool ground);
void flightStep(Flight *f, const Controls *c, float dt);
float jetThrust(Flight *f, const Controls *c, float sigma, float dt);           // the parts of flightStep that only jets need
float jetDrag(Flight *f, const Controls *c);
float jetGuard(const Flight *f, float pitch);
float jetBank(const Flight *f, float top);
void realHands(Flight *f, const Controls *c, float clmax, float qS, float qTail, float dt, float *pit, float *rol, float *rud);     // Realistic: from the stick to the control surfaces
void realMoments(const Flight *f, float cl, float sep, float b2v, float qSb, float *Mr, float *Mp, float *My);
void flightTrimFor(Flight *f, float ias);       // Realistic: set the trim so that it flies level at this speed, hands off
bool flightTrim(Flight *f, float secs);         // turn the wheel for so long, + = nose up; false if it has none
float flightTrimSpeed(const Flight *f);         // the speed it is trimmed for
void easyStunt(Flight *f, const Controls *c, float hi, float qS, float dt, float *pit, float *rol, float *yaw);     // Easy: rolls and loops
float easyRoom(const Aircraft *a);              // and the height above the ground they take, m
float glideRatio(const Aircraft *a);     // the best it does with the engine off, wheels and flaps up
float glideSpeed(const Aircraft *a);     // and the speed for it, m/s
float flightHeading(const Flight *f);   // radians 0..2pi
float flightPitch(const Flight *f);
float flightBank(const Flight *f);      // + = right wing down

float fSin(float a);
float fCos(float a);
float fSqrt(float a);
float fAtan2(float y, float x);
