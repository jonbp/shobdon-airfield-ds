// Aircraft performance data.  Speeds/masses follow published figures for the types;
// stability derivatives are tuned so handling difficulty rises through the list.
#include <string.h>
#include "flight.h"
#define KTS(k) ((k) * 0.514444f)
#define CL(v, a, b) ((v) < (a) ? (a) : (v) > (b) ? (b) : (v))

const Aircraft aircraft[NUM_AIRCRAFT] = {
{
    .name = "Ikarus C42", .role = "Microlight", .difficulty = "Easy", .stars = 1,
    .blurb = "Light, slow and forgiving. Gets off the grass in no time, but mind the wind.",
    .asi = 0, .cockpit = 0, .flapSteps = 2,
    .mass = 450, .S = 12.5f, .span = 9.45f, .chord = 1.32f, .ix = 700, .iy = 620, .iz = 1150,
    .cl0 = 0.32f, .cla = 4.8f, .clmax = 1.38f, .cd0 = 0.045f, .k = 0.058f, .clFlap = 0.42f, .cdFlap = 0.045f,
    .cma = -0.85f, .cmq = -15, .cmde = 0.55f, .clp = -0.50f, .clda = 0.095f, .clbeta = -0.09f,
    .cnbeta = 0.085f, .cnr = -0.13f, .cndr = 0.060f, .cnda = -0.006f, .cyb = -0.45f,
    .power = 59600, .tstatic = 1850, .eta = 0.8f, .rpmIdle = 900, .rpmMax = 2400, .torque = 0.10f, .slip = 0.15f,
    .vne = KTS(120), .gpos = 4.0f, .gneg = -2.0f, .vs1 = KTS(38), .vs0 = KTS(34), .vcruise = KTS(85), .vapp = KTS(55), .vrot = KTS(40),
    .gear = {{0.95f, 0, -1.25f}, {-0.45f, -0.95f, -1.25f}, {-0.45f, 0.95f, -1.25f}}, .sinkLimit = 4.2f,
    .eyeF = 0.35f, .eyeU = 0.45f, .assist = 1.0f,
    .group = GROUP_LIGHT, .engine = ENG_RATTLE, .len = 6.2f,
    .rollRate = 45, .rollV = KTS(85),
},
{
    .name = "Cessna 152", .role = "Trainer", .difficulty = "Easy", .stars = 1,
    .blurb = "The classic flying-club trainer. Stable, honest and ideal for a first solo.",
    .asi = 1, .cockpit = 0, .flapSteps = 3,
    .mass = 757, .S = 14.9f, .span = 10.2f, .chord = 1.5f, .ix = 1285, .iy = 1825, .iz = 2667,
    .cl0 = 0.31f, .cla = 4.7f, .clmax = 1.2f, .cd0 = 0.033f, .k = 0.058f, .clFlap = 0.36f, .cdFlap = 0.055f,
    .cma = -0.90f, .cmq = -14, .cmde = 0.60f, .clp = -0.47f, .clda = 0.085f, .clbeta = -0.089f,
    .cnbeta = 0.072f, .cnr = -0.110f, .cndr = 0.055f, .cnda = -0.006f, .cyb = -0.35f,
    .power = 82000, .tstatic = 2250, .eta = 0.86f, .rpmIdle = 700, .rpmMax = 2550, .torque = 0.12f, .slip = 0.18f,
    .vne = KTS(149), .gpos = 4.4f, .gneg = -1.8f, .vs1 = KTS(48), .vs0 = KTS(42), .vcruise = KTS(98), .vapp = KTS(62), .vrot = KTS(52),
    .gear = {{1.15f, 0, -1.15f}, {-0.40f, -1.15f, -1.15f}, {-0.40f, 1.15f, -1.15f}}, .sinkLimit = 4.5f,
    .eyeF = 0.25f, .eyeU = 0.40f, .assist = 1.0f,
    .group = GROUP_LIGHT, .engine = ENG_FLAT4, .len = 7.3f,
    .rollRate = 60, .rollV = KTS(104),
},
{
    .name = "PA-28 Warrior", .role = "Tourer", .difficulty = "Moderate", .stars = 2,
    .blurb = "Four-seat tourer with longer legs. Heavier, faster and it floats in the flare.",
    .asi = 1, .cockpit = 1, .flapSteps = 3,
    .mass = 1055, .S = 15.8f, .span = 10.7f, .chord = 1.6f, .ix = 1900, .iy = 2300, .iz = 3900,
    .cl0 = 0.26f, .cla = 4.6f, .clmax = 1.22f, .cd0 = 0.03f, .k = 0.056f, .clFlap = 0.38f, .cdFlap = 0.060f,
    .cma = -0.75f, .cmq = -13, .cmde = 0.55f, .clp = -0.46f, .clda = 0.072f, .clbeta = -0.085f,
    .cnbeta = 0.075f, .cnr = -0.10f, .cndr = 0.055f, .cnda = -0.005f, .cyb = -0.35f,
    .power = 119000, .tstatic = 2900, .eta = 0.86f, .rpmIdle = 700, .rpmMax = 2700, .torque = 0.16f, .slip = 0.20f,
    .vne = KTS(160), .gpos = 3.8f, .gneg = -1.5f, .vs1 = KTS(54), .vs0 = KTS(47), .vcruise = KTS(115), .vapp = KTS(68), .vrot = KTS(58),
    .gear = {{1.35f, 0, -1.10f}, {-0.45f, -1.50f, -1.10f}, {-0.45f, 1.50f, -1.10f}}, .sinkLimit = 4.2f,
    .eyeF = 0.20f, .eyeU = 0.50f, .assist = 0.8f,
    .group = GROUP_LIGHT, .engine = ENG_FLAT4, .len = 7.2f,
    .rollRate = 50, .rollV = KTS(111),
},
{
    .name = "ASK 21", .role = "Glider", .difficulty = "Moderate", .stars = 3,
    .blurb = "No engine! Winch up, then hunt for lift under the clouds and along windward ridges.",
    .asi = 0, .cockpit = 3, .glider = 1, .flapSteps = 0,
    .mass = 500, .S = 17.95f, .span = 17.0f, .chord = 1.05f, .ix = 3300, .iy = 900, .iz = 4000,
    .cl0 = 0.42f, .cla = 5.7f, .clmax = 1.28f, .cd0 = 0.01f, .k = 0.0215f, .cdBrake = 0.075f,
    .cma = -0.75f, .cmq = -19, .cmde = 0.52f, .clp = -0.55f, .clda = 0.115f, .clbeta = -0.08f,
    .cnbeta = 0.045f, .cnr = -0.045f, .cndr = 0.028f, .cnda = -0.005f, .cyb = -0.30f,
    .vne = KTS(151), .gpos = 6.5f, .gneg = -4.0f, .vs1 = KTS(36), .vs0 = KTS(36), .vcruise = KTS(49), .vapp = KTS(52), .vrot = KTS(38),
    .gear = {{1.30f, 0, -0.72f}, {-0.12f, 0, -0.78f}, {-4.3f, 0, -0.42f}}, .sinkLimit = 4.0f,
    .eyeF = 1.1f, .eyeU = 0.42f, .assist = 0.7f,
    .group = GROUP_LIGHT, .engine = ENG_NONE, .len = 8.35f,
    .rollRate = 50, .rollV = KTS(97),
},
{
    .name = "Chipmunk T.10", .role = "Vintage trainer", .difficulty = "Tricky", .stars = 3,
    .blurb = "Post-war RAF trainer. Lovely in the air, but the tailwheel keeps you honest.",
    .asi = 1, .cockpit = 1, .tailwheel = 1, .flapSteps = 2,
    .mass = 930, .S = 15.98f, .span = 10.47f, .chord = 1.53f, .ix = 1500, .iy = 1900, .iz = 3000,
    .cl0 = 0.22f, .cla = 4.5f, .clmax = 1.24f, .cd0 = 0.031f, .k = 0.060f, .clFlap = 0.28f, .cdFlap = 0.040f,
    .cma = -0.55f, .cmq = -11, .cmde = 0.60f, .clp = -0.43f, .clda = 0.105f, .clbeta = -0.055f,
    .cnbeta = 0.060f, .cnr = -0.09f, .cndr = 0.060f, .cnda = -0.007f, .cyb = -0.30f,
    .power = 108000, .tstatic = 2900, .eta = 0.84f, .rpmIdle = 600, .rpmMax = 2550, .torque = -0.26f, .slip = 0.30f,      // (a Gipsy Major turns the other way: this one swings to the right)
    .vne = KTS(155), .gpos = 6.0f, .gneg = -3.0f, .vs1 = KTS(50), .vs0 = KTS(45), .vcruise = KTS(100), .vapp = KTS(62), .vrot = KTS(50),
    .gear = {{0.62f, -1.35f, -1.35f}, {0.62f, 1.35f, -1.35f}, {-4.6f, 0, -0.45f}}, .sinkLimit = 3.8f,
    .eyeF = 0.10f, .eyeU = 0.65f, .assist = 0.45f,
    .group = GROUP_CLASSIC, .engine = ENG_RATTLE, .len = 7.75f,
    .rollRate = 70, .rollV = KTS(115),
},
{
    .name = "Pitts S-1", .role = "Aerobatic biplane", .difficulty = "Hard", .stars = 4,
    .blurb = "Rolls at 180 degrees a second and lands like a dropped brick. Twitchy fun.",
    .asi = 1, .cockpit = 2, .tailwheel = 1, .flapSteps = 0,
    .mass = 500, .S = 9.15f, .span = 5.28f, .chord = 0.95f, .ix = 330, .iy = 720, .iz = 900,
    .cl0 = 0.02f, .cla = 4.1f, .clmax = 0.98f, .cd0 = 0.04f, .k = 0.075f,
    .cma = -0.22f, .cmq = -8.5f, .cmde = 0.62f, .clp = -0.36f, .clda = 0.058f, .clbeta = -0.012f,
    .cnbeta = 0.060f, .cnr = -0.09f, .cndr = 0.085f, .cnda = -0.003f, .cyb = -0.35f,
    .power = 134000, .tstatic = 3200, .eta = 0.86f, .rpmIdle = 700, .rpmMax = 2700, .torque = 0.22f, .slip = 0.36f,
    .vne = KTS(176), .gpos = 7.5f, .gneg = -4.5f, .vs1 = KTS(54), .vs0 = KTS(54), .vcruise = KTS(125), .vapp = KTS(80), .vrot = KTS(60),
    .gear = {{0.50f, -0.80f, -1.15f}, {0.50f, 0.80f, -1.15f}, {-3.2f, 0, -0.35f}}, .sinkLimit = 3.5f,
    .eyeF = -0.55f, .eyeU = 0.62f, .assist = 0.1f,
    .group = GROUP_CLASSIC, .engine = ENG_FLAT4, .len = 4.7f,
    .rollRate = 180, .rollV = KTS(134),
},
{
    .name = "Spitfire Mk IX", .role = "WW2 fighter", .difficulty = "Expert", .stars = 5,
    .blurb = "1,700 horsepower and a very long nose. Ease the throttle in or it will bite.",
    .asi = 2, .cockpit = 4, .retract = 1, .tailwheel = 1, .flapSteps = 1,
    .mass = 3350, .S = 22.5f, .span = 11.23f, .chord = 2.0f, .ix = 9000, .iy = 12500, .iz = 20000,
    .cl0 = 0.12f, .cla = 4.6f, .clmax = 1.62f, .cd0 = 0.0195f, .k = 0.058f, .clFlap = 0.45f, .cdFlap = 0.085f, .cdGear = 0.022f,
    .cma = -0.20f, .cmq = -9.0f, .cmde = 0.42f, .clp = -0.42f, .clda = 0.05f, .clbeta = -0.05f,
    .cnbeta = 0.060f, .cnr = -0.09f, .cndr = 0.055f, .cnda = -0.005f, .cyb = -0.35f,
    .power = 1290000, .tstatic = 17000, .eta = 0.8f, .rpmIdle = 650, .rpmMax = 3000, .torque = 0.34f, .slip = 1.15f,
    .vne = KTS(391), .gpos = 8.0f, .gneg = -4.0f, .vs1 = KTS(77), .vs0 = KTS(67), .vcruise = KTS(240), .vapp = KTS(90), .vrot = KTS(80),
    .gear = {{0.75f, -0.90f, -1.75f}, {0.75f, 0.90f, -1.75f}, {-5.6f, 0, -0.45f}}, .sinkLimit = 3.8f,
    .eyeF = -0.90f, .eyeU = 0.85f, .assist = 0.0f,
    .group = GROUP_CLASSIC, .engine = ENG_V12, .len = 9.5f, .blades = 4, .guns = 2.3f, .punch = 1,
    .rollRate = 105, .rollV = KTS(175),
},
{
    .name = "Citation CJ4", .role = "Business jet", .difficulty = "Moderate", .stars = 2,
    .blurb = "Your first jet. Quick, but tame enough for the runway at Shobdon.",
    .asi = 2, .cockpit = 5, .retract = 1, .flapSteps = 2,
    .mass = 6500, .S = 30.7f, .span = 15.5f, .chord = 2.1f, .ix = 22000, .iy = 36000, .iz = 56000,
    .cl0 = 0.22f, .cla = 5.2f, .clmax = 1.45f, .cd0 = 0.021f, .k = 0.046f, .clFlap = 0.50f, .cdFlap = 0.060f, .cdGear = 0.022f, .cdBrake = 0.045f,
    .cma = -0.95f, .cmq = -18, .cmde = 0.75f, .clp = -0.45f, .clda = 0.060f, .clbeta = -0.09f,
    .cnbeta = 0.10f, .cnr = -0.14f, .cndr = 0.060f, .cnda = -0.003f, .cyb = -0.50f,
    .tstatic = 32200, .eta = 0.80f, .rpmIdle = 25, .rpmMax = 100,
    .vne = KTS(305), .gpos = 3.8f, .gneg = -1.5f, .vs1 = KTS(95), .vs0 = KTS(82), .vcruise = KTS(250), .vapp = KTS(103), .vrot = KTS(96),
    .gear = {{5.3f, 0, -1.55f}, {-0.55f, -2.0f, -1.55f}, {-0.55f, 2.0f, -1.55f}}, .sinkLimit = 4.2f,
    .eyeF = 4.3f, .eyeU = 0.75f, .assist = 0.9f,
    .group = GROUP_JET, .engine = ENG_JET, .len = 16.3f, .jets = 2, .noseF = 7.4f, .belly = 0.95f, .sweep = 0.22f,
    .spool = 0.42f, .mdd = 0.70f, .wave = 0.15f, .stop = 0.10f, .damp = 0.8f, .runway = 780, .base = "EGBJ",
    .rollRate = 45, .rollV = KTS(200),
},
{
    .name = "BAe 146", .role = "Regional jet", .difficulty = "Tricky", .stars = 3,
    .blurb = "Four small engines and huge flaps: the airliner that gets in where others cannot.",
    .asi = 2, .cockpit = 5, .retract = 1, .flapSteps = 4,
    .mass = 30000, .S = 77.3f, .span = 26.3f, .chord = 3.2f, .ix = 400000, .iy = 640000, .iz = 980000,
    .cl0 = 0.24f, .cla = 5.3f, .clmax = 1.55f, .cd0 = 0.024f, .k = 0.043f, .clFlap = 1.40f, .cdFlap = 0.090f, .cdGear = 0.022f, .cdBrake = 0.060f,
    .cma = -1.05f, .cmq = -22, .cmde = 1.35f, .clp = -0.45f, .clda = 0.050f, .clbeta = -0.09f,
    .cnbeta = 0.11f, .cnr = -0.16f, .cndr = 0.070f, .cnda = -0.003f, .cyb = -0.60f,
    .tstatic = 124000, .eta = 0.90f, .rpmIdle = 25, .rpmMax = 100,
    .vne = KTS(295), .gpos = 3.2f, .gneg = -1.2f, .vs1 = KTS(123), .vs0 = KTS(89), .vcruise = KTS(240), .vapp = KTS(112), .vrot = KTS(108),
    .gear = {{10.1f, 0, -2.75f}, {-0.65f, -2.35f, -2.75f}, {-0.65f, 2.35f, -2.75f}}, .sinkLimit = 4.2f,
    .eyeF = 11.2f, .eyeU = 0.95f, .assist = 0.8f,
    .group = GROUP_JET, .engine = ENG_JET, .len = 28.6f, .jets = 4, .noseF = 13.2f, .belly = 1.85f, .sweep = 0.27f,
    .spool = 0.34f, .mdd = 0.68f, .wave = 0.15f, .stop = 0.12f, .damp = 1.4f, .runway = 1150, .base = "EGBJ",
    .rollRate = 28, .rollV = KTS(200),
},
{
    .name = "Airbus A320", .role = "Airliner", .difficulty = "Tricky", .stars = 3,
    .blurb = "62 tonnes, and it takes a while to change its mind. Plan every turn early.",
    .asi = 2, .cockpit = 5, .retract = 1, .flapSteps = 4,
    .mass = 62000, .S = 122.6f, .span = 34.1f, .chord = 4.3f, .ix = 1350000, .iy = 2300000, .iz = 3500000,
    .cl0 = 0.24f, .cla = 5.5f, .clmax = 1.52f, .cd0 = 0.020f, .k = 0.040f, .clFlap = 1.15f, .cdFlap = 0.085f, .cdGear = 0.020f, .cdBrake = 0.045f,
    .cma = -1.10f, .cmq = -24, .cmde = 1.55f, .clp = -0.45f, .clda = 0.046f, .clbeta = -0.08f,
    .cnbeta = 0.12f, .cnr = -0.18f, .cndr = 0.075f, .cnda = -0.002f, .cyb = -0.65f,
    .tstatic = 236000, .eta = 0.80f, .rpmIdle = 22, .rpmMax = 100,
    .vne = KTS(350), .gpos = 3.0f, .gneg = -1.0f, .vs1 = KTS(142), .vs0 = KTS(107), .vcruise = KTS(280), .vapp = KTS(134), .vrot = KTS(130),
    .gear = {{11.0f, 0, -3.45f}, {-1.1f, -3.8f, -3.45f}, {-1.1f, 3.8f, -3.45f}}, .sinkLimit = 4.2f,
    .eyeF = 13.6f, .eyeU = 1.25f, .assist = 0.9f,
    .group = GROUP_JET, .engine = ENG_JET, .len = 37.6f, .jets = 2, .noseF = 16.4f, .belly = 2.05f, .sweep = 0.47f,
    .spool = 0.26f, .mdd = 0.78f, .wave = 0.15f, .stop = 0.13f, .damp = 1.8f, .runway = 1700, .base = "EGBB",
    .rollRate = 15, .rollV = KTS(140), .fbw = 1,
},
{
    .name = "Boeing 747", .role = "Jumbo jet", .difficulty = "Hard", .stars = 4,
    .blurb = "230 tonnes, as long as seven Spitfires. The cockpit is three floors up.",
    .asi = 2, .cockpit = 5, .retract = 1, .flapSteps = 5,
    .mass = 230000, .S = 525, .span = 64.4f, .chord = 9.0f, .ix = 18000000, .iy = 32000000, .iz = 48000000,
    .cl0 = 0.22f, .cla = 5.0f, .clmax = 1.32f, .cd0 = 0.018f, .k = 0.046f, .clFlap = 0.92f, .cdFlap = 0.085f, .cdGear = 0.018f, .cdBrake = 0.040f,
    .cma = -1.10f, .cmq = -24, .cmde = 1.40f, .clp = -0.42f, .clda = 0.045f, .clbeta = -0.08f,
    .cnbeta = 0.12f, .cnr = -0.20f, .cndr = 0.080f, .cnda = -0.002f, .cyb = -0.65f,
    .tstatic = 1080000, .eta = 0.80f, .rpmIdle = 24, .rpmMax = 100,
    .vne = KTS(365), .gpos = 3.0f, .gneg = -1.0f, .vs1 = KTS(143), .vs0 = KTS(110), .vcruise = KTS(300), .vapp = KTS(140), .vrot = KTS(140),
    .gear = {{22.5f, 0, -5.6f}, {-2.0f, -5.5f, -5.6f}, {-2.0f, 5.5f, -5.6f}}, .sinkLimit = 4.2f,
    .eyeF = 26.5f, .eyeU = 3.9f, .assist = 0.8f,
    .group = GROUP_JET, .engine = ENG_JET, .len = 70.7f, .jets = 4, .noseF = 30.5f, .belly = 3.5f, .sweep = 0.75f,
    .spool = 0.20f, .mdd = 0.85f, .wave = 0.15f, .stop = 0.12f, .damp = 2.2f, .runway = 1850, .base = "EGBP",
    .rollRate = 20, .rollV = KTS(220),
},
{
    .name = "Typhoon FGR4", .role = "Jet fighter", .difficulty = "Hard", .stars = 4,
    .blurb = "Afterburners, 9 g and faster than sound. It crosses the whole map in seven minutes.",
    .asi = 3, .cockpit = 6, .retract = 1, .flapSteps = 0,
    .mass = 14500, .S = 51.2f, .span = 10.95f, .chord = 5.5f, .ix = 26000, .iy = 95000, .iz = 115000,
    .cl0 = 0.20f, .cla = 3.5f, .clmax = 1.45f, .cd0 = 0.018f, .k = 0.115f, .cdGear = 0.020f, .cdBrake = 0.055f,
    .cma = -0.32f, .cmq = -5.0f, .cmde = 0.34f, .clp = -0.28f, .clda = 0.031f, .clbeta = -0.03f,
    .cnbeta = 0.14f, .cnr = -0.25f, .cndr = 0.080f, .cnda = 0, .cyb = -0.70f,
    .tstatic = 180000, .eta = 0.04f, .rpmIdle = 30, .rpmMax = 100,
    .vne = KTS(800), .gpos = 9.0f, .gneg = -3.0f, .vs1 = KTS(108), .vs0 = KTS(108), .vcruise = KTS(420), .vapp = KTS(136), .vrot = KTS(122),
    .gear = {{4.3f, 0, -1.95f}, {-0.75f, -1.9f, -1.95f}, {-0.75f, 1.9f, -1.95f}}, .sinkLimit = 4.6f,
    .eyeF = 4.6f, .eyeU = 1.05f, .assist = 0.4f,
    .group = GROUP_JET, .engine = ENG_JET, .len = 16.0f, .jets = 2, .agile = 1, .noseF = 8.3f, .belly = 1.0f, .sweep = 1.30f,
    .spool = 0.65f, .mdd = 0.92f, .wave = 0.014f, .stop = 0.75f, .damp = 0.6f, .runway = 800, .base = "EGVA", .guns = 0.7f, .punch = 1,
    .rollRate = 240, .rollV = KTS(350), .fbw = 1,
},
{
    .name = "Twin Star", .role = "Modern twin", .difficulty = "Moderate", .stars = 2,
    .blurb = "Two quiet diesels and long slim wings. A fast, steady tourer. Remember the wheels!",
    .asi = 1, .cockpit = 1, .retract = 1, .flapSteps = 2,
    .mass = 1785, .S = 16.3f, .span = 13.4f, .chord = 1.27f, .ix = 5200, .iy = 3600, .iz = 8400,
    .cl0 = 0.30f, .cla = 5.2f, .clmax = 1.62f, .cd0 = 0.0245f, .k = 0.036f, .clFlap = 0.42f, .cdFlap = 0.055f, .cdGear = 0.018f,
    .cma = -0.90f, .cmq = -16, .cmde = 0.60f, .clp = -0.50f, .clda = 0.075f, .clbeta = -0.085f,
    .cnbeta = 0.080f, .cnr = -0.11f, .cndr = 0.055f, .cnda = -0.006f, .cyb = -0.35f,
    .power = 250000, .tstatic = 5500, .eta = 0.80f, .rpmIdle = 700, .rpmMax = 2300, .torque = 0.06f, .slip = 0.10f,
    .vne = KTS(188), .gpos = 3.8f, .gneg = -1.5f, .vs1 = KTS(64), .vs0 = KTS(57), .vcruise = KTS(145), .vapp = KTS(80), .vrot = KTS(70),
    .gear = {{1.75f, 0, -1.15f}, {-0.40f, -1.45f, -1.15f}, {-0.40f, 1.45f, -1.15f}}, .sinkLimit = 4.2f,
    .eyeF = 0.50f, .eyeU = 0.55f, .assist = 0.9f,
    .group = GROUP_LIGHT, .engine = ENG_FLAT4, .len = 8.6f, .belly = 0.65f, .blades = 3, .propX = 1.75f,
    .rollRate = 45, .rollV = KTS(126),
},
{
    .name = "P-51D Mustang", .role = "WW2 fighter", .difficulty = "Expert", .stars = 5,
    .blurb = "The long-range escort. Faster than a Spitfire, but it needs more room to turn.",
    .asi = 2, .cockpit = 4, .retract = 1, .tailwheel = 1, .flapSteps = 2,
    .mass = 3900, .S = 21.8f, .span = 11.28f, .chord = 1.95f, .ix = 10500, .iy = 15500, .iz = 24500,
    .cl0 = 0.20f, .cla = 4.7f, .clmax = 1.38f, .cd0 = 0.0150f, .k = 0.060f, .clFlap = 0.50f, .cdFlap = 0.075f, .cdGear = 0.022f,
    .cma = -0.24f, .cmq = -9.5f, .cmde = 0.42f, .clp = -0.42f, .clda = 0.052f, .clbeta = -0.05f,
    .cnbeta = 0.065f, .cnr = -0.09f, .cndr = 0.058f, .cnda = -0.005f, .cyb = -0.35f,
    .power = 1283000, .tstatic = 17500, .eta = 0.82f, .rpmIdle = 650, .rpmMax = 3000, .torque = 0.34f, .slip = 1.15f,
    .vne = KTS(400), .gpos = 8.0f, .gneg = -4.0f, .vs1 = KTS(89), .vs0 = KTS(76), .vcruise = KTS(255), .vapp = KTS(98), .vrot = KTS(84),
    .gear = {{0.75f, -1.80f, -1.75f}, {0.75f, 1.80f, -1.75f}, {-5.1f, 0, -0.43f}}, .sinkLimit = 3.9f,
    .eyeF = -0.45f, .eyeU = 0.85f, .assist = 0.0f,
    .group = GROUP_CLASSIC, .engine = ENG_V12, .len = 9.8f, .blades = 4, .guns = 2.3f, .punch = 1,
    .rollRate = 95, .rollV = KTS(250),
},
{
    .name = "Mosquito FB.VI", .role = "WW2 fighter-bomber", .difficulty = "Hard", .stars = 4,
    .blurb = "Two Merlins and four cannon in a wooden airframe. Hits hard, turns slowly.",
    .asi = 2, .cockpit = 4, .retract = 1, .tailwheel = 1, .flapSteps = 2,
    .mass = 7800, .S = 42.2f, .span = 16.5f, .chord = 2.6f, .ix = 46000, .iy = 52000, .iz = 92000,
    .cl0 = 0.20f, .cla = 4.8f, .clmax = 1.27f, .cd0 = 0.0170f, .k = 0.058f, .clFlap = 0.52f, .cdFlap = 0.070f, .cdGear = 0.020f,
    .cma = -0.30f, .cmq = -11.0f, .cmde = 0.45f, .clp = -0.44f, .clda = 0.052f, .clbeta = -0.05f,
    .cnbeta = 0.070f, .cnr = -0.10f, .cndr = 0.060f, .cnda = -0.005f, .cyb = -0.35f,
    .power = 2440000, .tstatic = 36000, .eta = 0.80f, .rpmIdle = 650, .rpmMax = 3000, .torque = 0.20f, .slip = 0.70f,
    .vne = KTS(370), .gpos = 6.5f, .gneg = -3.0f, .vs1 = KTS(94), .vs0 = KTS(79), .vcruise = KTS(235), .vapp = KTS(103), .vrot = KTS(88),
    .gear = {{1.00f, -2.45f, -1.95f}, {1.00f, 2.45f, -1.95f}, {-7.4f, 0, -0.25f}}, .sinkLimit = 3.9f,
    .eyeF = 1.30f, .eyeU = 1.00f, .assist = 0.2f,
    .group = GROUP_CLASSIC, .engine = ENG_V12, .len = 12.5f, .blades = 3, .propX = 2.45f, .guns = 0.35f, .punch = 2,
    .rollRate = 65, .rollV = KTS(215),
},
};

// ---------------------------------------------------------------- jets
// These run at every step, but live here in main memory: ITCM is all but full.
static float glideDrag(const Aircraft *a) { return a->cd0 + (a->retract ? 0 : a->cdGear) + (a->glider || a->jets ? 0 : 0.006f); }     // (0.006: the propeller, as in flightStep)
float glideRatio(const Aircraft *a) { return 0.5f / fSqrt(glideDrag(a) * a->k); }
float glideSpeed(const Aircraft *a) { return fSqrt(a->mass * 9.81f / (0.6125f * a->S * fSqrt(glideDrag(a) / a->k))); }

float jetThrust(Flight *f, const Controls *c, float sigma, float dt)
{
    const Aircraft *a = f->ac;
    float room = (a->vne * 0.97f - f->ias) / (a->vne * 0.05f);          // the engine computer never pushes it past its limit
    float want = engineOff(f) ? 0 : CL(room, 0, 1) * c->throttle, span = a->rpmMax - a->rpmIdle, n = (f->rpm - a->rpmIdle) / span;
    if (n < 0) n = 0;
    n += CL(want - n, -a->spool * dt, a->spool * dt);
    f->rpm = a->rpmIdle + span * n;
    f->fuel -= n * dt * (1.0f / 14400.0f);
    if (f->fuel < 0) f->fuel = 0;
    return a->tstatic * n * (0.25f + 0.75f * sigma) * (1 - a->eta * f->mach);
}

float jetDrag(Flight *f, const Controls *c)
{
    const Aircraft *a = f->ac;
    f->mach = f->tas / (340.3f - 0.0041f * CL((float)f->y, 0, 11000));
    float over = f->mach - a->mdd, d = 0;
    if (over > 0) { d = over * over * 12; if (d > a->wave) d = a->wave; }
    if (f->onGround) return d + (c->brake ? a->stop : 0);
    return d + (c->airbrake ? a->cdBrake : 0);
}

// Fly-by-wire: calms the pitch and will not let the pilot stall it or pull its wings off.
float jetGuard(const Flight *f, float pit)
{
    const Aircraft *a = f->ac;
    float top = (a->clmax - a->cl0) / a->cla * 0.86f, g = f->g - a->gpos * 0.9f, low = a->gneg * 0.8f - f->g;
    pit -= f->q * 0.35f;
    if (f->alpha > top) pit -= (f->alpha - top) * 4;
    if (g > 0) pit -= g * 0.12f;
    if (low > 0) pit += low * 0.12f;
    return pit;
}

// How steeply it can turn on Easy: no more than the wing can hold at this speed.
float jetBank(const Flight *f, float top)
{
    float x = f->ac->vs1 / (f->ias + 1);
    x *= x * 1.35f;                                         // 1 / load factor
    float b = x > 0.95f ? 0.3f : 1.5708f - x - x * x * x * 0.1667f;
    return b < top ? b : top;
}

// The height above the ground that rolls and loops take on Easy.
float easyRoom(const Aircraft *a) { float h = a->vs1 * a->vs1 * 0.15f; return h > 200 ? h : 200; }

// Easy, with L and R held: the stick rolls and loops the aircraft for as long as it is held over.  Let go, and it comes back to level
// flight by itself, by the shortest way.  Any type can do it, from any speed: where a real one would run out of speed, this one is helped along.
void easyStunt(Flight *f, const Controls *c, float hi, float qS, float dt, float *pit, float *rol, float *yaw)
{
    const Aircraft *a = f->ac;
    float V = f->tas + 1, W = a->mass * 9.81f, bank = flightBank(f), flat = fSqrt(CL(1 - f->fwd.y * f->fwd.y, 0, 1)), down = f->fwd.y < 0 ? -f->fwd.y : 0;
    float stick = c->stunt ? *pit : 0, turn = c->stunt ? *rol : 0;
    if (!f->stunt) f->stunt = STUNT_ON;
    // With just enough room left to come out of it, it does, and stays out until both are let go.  A loop needs no help on the way down,
    // as pulling is the way out: it only has to start high enough, the second and third time round as well.
    float room = easyRoom(a), need = -f->vs * 3 + V * V * 0.06f * down + (1 - f->up.y) * room * 0.2f + room * 0.25f;
    if (turn == 0 && stick >= 0) need = f->up.y > 0.7f && f->fwd.y > 0 ? room * 0.85f : 0;
    if (f->agl < need) f->stunt = STUNT_LOW;
    if (f->stunt == STUNT_LOW) stick = turn = 0;
    // which way the nose gets to the horizon: +1 pull, -1 push.  On its back it pushes while it rolls, but pointing well down it is quicker to pull through
    float way = CL(f->fwd.y < 0.06f ? f->up.y * 6 + 1 + (down > 0.3f ? (down - 0.3f) * 5 : 0) : f->up.y * 4, -1, 1);
    // roll: a full turn takes three or four seconds, in the airliners six
    float want = turn * (a->mass > 20000 && !a->agile ? 1.1f : a->agile ? 2.4f : 1.8f);
    if (turn < 0.05f && turn > -0.05f) want = stick > 0.05f || stick < -0.05f || (down > 0.3f && way > 0 && f->up.y < 0) ? 0 : CL(-bank * 1.6f, -1.4f, 1.4f) * flat;
    *rol = want * a->span * 0.5f / V * -a->clp / a->clda + (want - f->p) * 1.5f;
    *yaw = f->beta * 2.5f - f->r * 0.1f;
    // loop: about ten seconds, or as tight as the wing and the airframe allow
    float most = a->gpos < 5 ? a->gpos : 5, n;
    if (stick > 0.05f) n = f->up.y + stick * (0.62f + 0.3f * down) * V / 9.81f;
    else if (stick < -0.05f) n = f->up.y + stick * 2;
    else n = f->up.y + way * (0.06f - f->fwd.y) * V * 0.16f;                            // the nose to the horizon, whichever way up
    n = CL(n, a->gneg * 0.55f, most);
    float aw = CL((n * W / (qS + 1) - a->cl0) / a->cla, -0.8f * hi, hi);
    *pit = 0.02f + (-a->cma / a->cmde) * (aw - 0.02f) + ((aw - f->alpha) * 2.0f - (f->q - (n - f->up.y) * 9.81f / V) * 0.36f) * CL(9600 / (V * V), 0.3f, 2.5f);
    // never slower than it can fly, and downhill no faster than keeps the circle small
    float top = down > 0.3f ? a->vs1 * (a->guns > 0 ? 2.4f : 1.85f) : a->agile ? a->vne * 0.75f : a->vcruise;
    float slow = (a->vs1 * 1.7f - f->ias) / a->vs1, fast = (f->ias - top) / a->vs1, k = 0;
    if (slow > 0 && f->fwd.y > -0.2f) k = CL(slow * 3, 0, 1.4f);
    if (fast > 0 && down > 0.05f) k = -CL(fast * 3, 0, 1.9f);
    k *= 9.81f * dt;
    f->v.x += f->fwd.x * k; f->v.y += f->fwd.y * k; f->v.z += f->fwd.z * k;
    f->trim = f->easyI = 0;
    f->hold = CL(f->fwd.y, 0.04f, 0.2f);
    bool steep = c->fight || a->agile;                      // back where the ordinary handling could have taken it
    if (!c->stunt && f->up.y > (steep ? 0.25f : 0.7f) && f->fwd.y < 0.35f && f->fwd.y > -0.02f) f->stunt = STUNT_NONE;
}

// ---------------------------------------------------------------- Realistic
// Nothing here helps the pilot.  It makes the controls as strong as real ones: the stops are set so that full back stick just stalls
// the wing, full rudder gives a sideslip rather than a spin, and at speed the air pushes back harder than an arm can.
#define G 9.81f
static float alphaFor(const Aircraft *a, float flap, float n, float qS) { return (n * a->mass * G / (qS + 1) - a->cl0 - a->clFlap * flap * 0.85f) / a->cla; }
static float flapPush(const Aircraft *a, float flap) { return a->clFlap * flap * 0.06f; }      // nose-down moment of the flaps, as in flightStep

// Airbus normal law and the Typhoon's carefree handling.  With the stick let go it keeps its flight path; it will not stall, nor break.
static void flyByWire(Flight *f, float clmax, float qS, float dt, float *pit, float *rol, float *rud)
{
    const Aircraft *a = f->ac;
    float V = f->tas + 1, k = a->agile ? 0.5f : 0.84f, level = f->fwd.x * f->fwd.x + f->fwd.z * f->fwd.z, stick = *pit, bank = flightBank(f);
    float n = f->up.y > k ? level / f->up.y : level * f->up.y / (k * k);                       // what holds the flight path, in turns of up to 33 degrees (Typhoon: 60)
    if (n < -1) n = -1;
    n += stick * (a->agile ? stick > 0 ? 8 : 3.5f : stick > 0 ? 1.5f : 1.0f);
    float fast = f->ias - a->vne * 0.96f;
    if (fast > 0) n += fast * 0.03f;                        // overspeed: it raises the nose itself
    float most = clmax * 0.90f * qS / (a->mass * G), stop = a->agile ? a->gpos * 0.94f : f->flapPos > 0 ? 2 : 2.5f;      // what the wing can carry, and what it may
    n = CL(n, f->flapPos > 0 ? 0 : a->gneg, most < stop ? most : stop);
    float top = (clmax * 0.90f - a->cl0 - a->clFlap * f->flapPos * 0.85f) / a->cla, need = alphaFor(a, f->flapPos, n, qS) + f->easyI;
    if (need < top) f->easyI = CL(f->easyI + (n - f->g) * a->mass * G / (qS * a->cla + 1) * 0.25f * dt, -0.06f, 0.06f);
    need = CL(need, -0.15f, top);
    float turn = (n - f->up.y) * G / V;
    *pit = (-a->cma * (need - f->neutral) + flapPush(a, f->flapPos) - a->cmq * turn * a->chord * 0.5f / V) / a->cmde + ((need - f->alpha) * (a->agile ? 2.0f : 1.2f) - (f->q - turn) * (a->agile ? 0.36f : 1.2f)) * CL(9600 / (V * V), 0.3f, 2.5f);
    float want = *rol * a->rollRate * (1 / 57.3f);
    if (!a->agile) {                                        // holds the bank it is left with, up to 33 degrees; never past 67
        if (*rol > 0.03f || *rol < -0.03f) { f->hold = bank; want = CL(want, (-1.17f - bank) * 1.5f, (1.17f - bank) * 1.5f); }
        else { f->hold = CL(f->hold, -0.576f, 0.576f); want = CL((f->hold - bank) * 1.2f, -0.13f, 0.13f); }
    }
    *rol = want * a->span * 0.5f / V * -a->clp / a->clda + (want - f->p) * (a->agile ? 0.8f : 1.5f);
    *rud += f->beta * 2.5f - f->r * 0.1f;
}

void realHands(Flight *f, const Controls *c, float clmax, float qS, float qTail, float dt, float *pit, float *rol, float *rud)
{
    const Aircraft *a = f->ac;
    float V = f->tas + 1, W = a->mass * G;
    // rudder: full pedal holds a steady sideslip of about this much; the propeller's wind on it counts in full
    float slip = a->jets ? 0.18f : a->glider || a->tailwheel ? 0.34f : 0.28f, feet = a->vapp * 1.5f / V, k = a->cnbeta * slip / a->cndr;
    if (feet < 1) k *= feet * feet;
    if (!f->onGround || !a->tailwheel) *rud *= (qS * k + qTail - qS) / (qTail + 1);       // (rolling on a tailwheel the brakes lend a hand)
    if (a->fbw && !f->onGround) { flyByWire(f, clmax, qS, dt, pit, rol, rud); *pit = CL(*pit, -1, 1); *rol = CL(*rol, -1, 1); *rud = CL(*rud, -1, 1); return; }
    // ailerons
    k = a->rollRate * (1 / 57.3f) * a->span * 0.5f / a->rollV * -a->clp / a->clda;
    float arm = a->rollV / V;
    if (arm < 1) k *= a->guns > 0 ? arm * arm : arm;
    *rol *= k;
    // elevator: from where the trim leaves it to the stop, or to as many g as anybody would pull on purpose
    float s = *pit, far, n;
    if (f->winch && s > 0) s *= 0.22f;                      // the cable pulls at a hook under the belly: held right back, it climbs at 45 degrees
    if (s > 0) {
        far = (clmax - a->cl0 - a->clFlap * f->flapPos * 0.85f) / a->cla * 1.3f;
        n = a->gpos * 0.85f;
    } else {
        far = (-0.6f * a->clmax - a->cl0) / a->cla;
        n = a->gneg * 0.7f;
        s = -s;
    }
    float lim = alphaFor(a, f->flapPos, n, qS);
    if (*pit > 0 ? lim < far : lim > far) far = lim; else n = (*pit > 0 ? clmax : -0.6f * a->clmax) * qS / W;
    float cm = -a->cma * (far - f->neutral) - a->cmq * (n - 1) * G / V * a->chord * 0.5f / V * CL(V / a->vs1 - 0.5f, 0, 1);
    if (*pit > 0) cm += flapPush(a, f->flapPos);
    *pit = CL(cm * s / a->cmde, -1, 1);
}

// What a wing does while the aircraft rolls and yaws.  Flying, the rising half is held back, so every roll wants some rudder.  Stalled, the
// half that goes down stalls deeper: it keeps going down and drags the nose round after it, and that is a spin.
void realMoments(const Flight *f, float cl, float sep, float b2v, float qSb, float *Mr, float *Mp, float *My)
{
    const Aircraft *a = f->ac;
    float p = f->p * b2v, r = f->r * b2v, lost = a->fbw || f->onGround ? 0 : sep;        // (a three-point landing is a stall too, but the wheels steady it)
    *Mr += qSb * lost * (-a->clp * CL(p, -0.12f, 0.12f) + 0.15f * CL(r, -0.2f, 0.2f));
    *My += qSb * (-0.11f * cl * p * (1 - lost) + lost * 0.25f * CL(p, -0.08f, 0.08f));
    *Mr += (a->iy - a->iz) * f->q * f->r;                   // the spinning mass: it is what holds the nose up in a spin
    *Mp += (a->iz - a->ix) * f->p * f->r;
    *My += (a->ix - a->iy) * f->p * f->q;
}

static float trimPush(const Flight *f) { return flapPush(f->ac, f->flapPos) / -f->ac->cma; }
static float trimLimit(const Aircraft *a, float ias) { return alphaFor(a, 0, 1, 0.6125f * ias * ias * a->S); }
void flightTrimFor(Flight *f, float ias) { f->neutral = alphaFor(f->ac, f->flapPos, 1, 0.6125f * ias * ias * f->ac->S) + trimPush(f); }
bool flightTrim(Flight *f, float secs)
{
    const Aircraft *a = f->ac;
    if (a->fbw) return false;
    float turn = trimLimit(a, a->vapp) - trimLimit(a, a->vapp * 1.6f);      // from the approach to a fast cruise in about five seconds
    f->neutral = CL(f->neutral + turn * 0.25f * secs, trimLimit(a, a->vne), trimLimit(a, a->vs1 * 1.1f));
    return true;
}
float flightTrimSpeed(const Flight *f)
{
    const Aircraft *a = f->ac;
    float cl = a->cl0 + a->clFlap * f->flapPos * 0.85f + a->cla * (f->neutral - trimPush(f));
    return cl > 0.02f ? fSqrt(a->mass * G / (0.6125f * a->S * cl)) : a->vne;
}

// Set-up runs once per flight, so it lives here in main memory rather than beside flightStep in ITCM.
void flightInit(Flight *f, const Aircraft *ac, double x, double y, double z, float hdg, float speed, bool ground)
{
    memset(f, 0, sizeof *f);
    f->ac = ac;
    f->x = x; f->y = y; f->z = z;
    float pitch = 0;
    if (ground && ac->tailwheel) {                  // sit on the tail
        const fvec *m = &ac->gear[0], *t = &ac->gear[2];
        pitch = fAtan2(t->z - m->z, m->x - t->x);
    }
    float s = fSin(hdg), c = fCos(hdg), sp = fSin(pitch), cp = fCos(pitch);
    f->fwd = (fvec){s * cp, sp, -c * cp};
    f->right = (fvec){c, 0, s};
    fvec r = f->right, w = f->fwd;
    f->up = (fvec){r.y * w.z - r.z * w.y, r.z * w.x - r.x * w.z, r.x * w.y - r.y * w.x};
    f->v = (fvec){f->fwd.x * speed, 0, f->fwd.z * speed};
    f->groundN = (fvec){0, 1, 0};
    f->gearPos = 1;
    f->fuel = 1;
    f->rpm = ac->rpmIdle;
    f->neutral = 0.02f;
    if (ac->power > 0) {                            // rigged to fly straight in the cruise, at 70% power
        float V = ac->vcruise, v0 = ac->power * ac->eta / ac->tstatic;
        f->rig = ac->torque * ac->power * ac->eta * 0.7f / fSqrt(V * V + v0 * v0) * (1 - 1 / 1.3f) / (0.6125f * V * V * ac->S);
    }
    if (ground) {
        float low = 0;
        for (int i = 0; i < 3; i++) {
            float h = f->fwd.y * ac->gear[i].x + f->right.y * ac->gear[i].y + f->up.y * ac->gear[i].z;
            if (h < low) low = h;
        }
        f->y = y - low - 0.03f;
        f->onGround = true;
    }
}
