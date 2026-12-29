// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Stephane Schmitz
//
// Anvil - an analogue-style percussion synthesizer for the MPC: two VCOs with a decay envelope, noise, a 4-pole
// low-pass / high-pass filter, a VCA, an eight-step pitch and velocity sequencer and a patch bay (engine.h has
// the sound). Every control of its front panel is a parameter here. Since 1.1: an effect slot for each VCO
// (38 types, fx.h, as Noema's), PRE (before the mixer) or POST (a send whose return joins after the VCA).
//
// Host patterns (as Felis and Terrarium): a choice is an equal part of a Q-Link's turn (zone()); the plugin's
// answers to the host (a program's values, the step light, the keys springing back) are told from process();
// never a display update.

#include "mpc_plugin.h"

#include "engine.h"
#include "program_levels.h"
#include "trace.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace {

using namespace anvil;

// ------------------------------------------------------------------------------------- parameters
// The order is permanent (projects keep parameter numbers): new parameters go at the end.
enum P
{
    kV1Freq = 0, kV1Shape, kV1Env, kSeqMod, kV1Level, kVcoDecay,
    kV2Freq, kV2Shape, kV2Env, kSync, kV2Level, kFm,
    kNoiseColor, kNoise, kVcaMode, kVcaDecay, kVolume,
    kVcfMode, kCutoff, kRes, kVcfDecay, kVcfEnv, kVcfMod,
    kTempo, kClock, kScale,
    kPitch1, kVel1 = kPitch1 + kSteps,
    kTrigger = kVel1 + kSteps, kRun, kAdvance, kStepView,
    kCable1 = kStepView + 1,                     // each cable: its source, its destination, its amount
    kNoteMode = kCable1 + 3 * kCables, kRange, kQuantize, kLength, kVcoReset,
    kProgram, kProgramView,
    kFxBase,                                     // 1.1: each VCO's effect: type, mix, two parameters, PRE or POST
    kNumParams = kFxBase + 2 * 5
};
static_assert(kTrigger == 42 && kCable1 == 46 && kNoteMode == 64 && kFxBase == 71 && kNumParams == 81, "the parameters' numbers are permanent");
constexpr int kFxType = 0, kFxMix = 1, kFxP1 = 2, kFxP2 = 3, kFxPlace = 4;
inline int fxParam(int slot, int which) { return kFxBase + 5 * slot + which; }

const double kScaleQuarters[8] = {1.0, 0.5, 0.25, 0.125, 2.0 / 3.0, 1.0 / 3.0, 1.0 / 6.0, 1.0 / 12.0};
const float kRangeOct[3] = {5.0f, 2.0f, 1.0f};

// for the programs: a decay's knob for a time, a cutoff's for a frequency, a FREQUENCY for Hz
inline float D(float seconds) { return 100.0f * std::log2(seconds / 0.004f) / 11.0f; }
inline float CUT(float hz) { return 100.0f * std::log(hz / 20.0f) / std::log(1000.0f); }
inline float HZ(float hz) { return std::log2(hz / kBaseHz); }

// ------------------------------------------------------------------------------------- factory programs
struct Set { int p; float v; };
struct ProgramDef { const char* name; std::vector<Set> sets; };

#define VEL(a, b, c, d, e, f, g, h) {kVel1, a}, {kVel1 + 1, b}, {kVel1 + 2, c}, {kVel1 + 3, d}, {kVel1 + 4, e}, {kVel1 + 5, f}, {kVel1 + 6, g}, {kVel1 + 7, h}
#define PIT(a, b, c, d, e, f, g, h) {kPitch1, a}, {kPitch1 + 1, b}, {kPitch1 + 2, c}, {kPitch1 + 3, d}, {kPitch1 + 4, e}, {kPitch1 + 5, f}, {kPitch1 + 6, g}, {kPitch1 + 7, h}
// semitones on a one-octave PITCH range, quantized
#define SEMI(a, b, c, d, e, f, g, h) {kRange, 2}, {kQuantize, 1}, PIT(a * 100.0f / 12, b * 100.0f / 12, c * 100.0f / 12, d * 100.0f / 12, e * 100.0f / 12, f * 100.0f / 12, g * 100.0f / 12, h * 100.0f / 12)
#define CABLE(k, s, d, a) {kCable1 + 3 * (k), (float)(s)}, {kCable1 + 3 * (k) + 1, (float)(d)}, {kCable1 + 3 * (k) + 2, a}
#define OSC1(hz, shape, lvl) {kV1Freq, HZ(hz)}, {kV1Shape, shape}, {kV1Level, lvl}
#define OSC2(hz, shape, lvl) {kV2Freq, HZ(hz)}, {kV2Shape, shape}, {kV2Level, lvl}
#define FILTER(hp, hz, res, env, dec) {kVcfMode, hp}, {kCutoff, CUT(hz)}, {kRes, res}, {kVcfEnv, env}, {kVcfDecay, D(dec)}
// VCO k's effect (k: 0 or 1; post: 1 POST, 0 PRE)
#define FX(k, type, mix, p1, p2, post) {fxParam(k, kFxType), (float)(anvfx::type)}, {fxParam(k, kFxMix), mix}, {fxParam(k, kFxP1), p1}, \
                                        {fxParam(k, kFxP2), p2}, {fxParam(k, kFxPlace), (float)(post)}

const std::vector<ProgramDef>& factoryPrograms()
{
    static const std::vector<ProgramDef> progs = {
        // ---- drums
        {"ANVIL KICK", {OSC1(45, 0, 85), {kV1Env, 45}, {kVcoDecay, D(0.06f)}, {kSeqMod, 1}, FILTER(0, 900, 10, 30, 0.15f),
                        {kVcaDecay, D(0.45f)}, VEL(100, 0, 0, 0, 100, 0, 0, 0)}},
        {"DEEP KICK", {OSC1(38, 0, 90), {kV1Env, 55}, {kVcoDecay, D(0.12f)}, {kSeqMod, 1}, FILTER(0, 400, 20, 25, 0.3f),
                       {kVcaDecay, D(1.2f)}, VEL(100, 0, 0, 0, 0, 0, 60, 0)}},
        {"CLICK KICK", {OSC1(52, 0, 85), {kV1Env, 40}, {kVcoDecay, D(0.04f)}, {kSeqMod, 1}, {kNoise, 35},
                        FILTER(0, 300, 0, 60, 0.03f), {kVcaDecay, D(0.35f)}, VEL(100, 0, 0, 0, 100, 0, 0, 0)}},
        {"ZAP KICK", {OSC1(50, 1, 70), {kV1Env, 80}, {kVcoDecay, D(0.09f)}, {kSeqMod, 1}, FILTER(0, 500, 50, 50, 0.08f),
                      {kVcaDecay, D(0.4f)}, VEL(100, 0, 0, 0, 100, 0, 0, 0)}},
        {"SNARE", {OSC1(190, 0, 60), {kV1Env, 25}, {kVcoDecay, D(0.05f)}, OSC2(330, 0, 25), {kSeqMod, 1}, {kNoise, 85},
                   FILTER(0, 3500, 15, 20, 0.12f), {kVcaDecay, D(0.22f)}, VEL(0, 0, 0, 0, 100, 0, 0, 25)}},
        {"CLOSED HAT", {{kV1Level, 0}, {kNoise, 100}, {kSeqMod, 1}, FILTER(1, 7000, 20, 0, 0.1f), {kVcaDecay, D(0.06f)},
                        VEL(80, 40, 100, 40, 80, 40, 100, 40)}},
        {"OPEN HAT", {OSC1(3100, 1, 20), OSC2(4100, 1, 20), {kNoise, 100}, {kSeqMod, 1}, FILTER(1, 6000, 25, 0, 0.1f),
                      {kVcaDecay, D(0.45f)}, VEL(0, 0, 100, 0, 0, 0, 100, 0)}},
        {"RIMSHOT", {OSC1(480, 0, 70), {kV1Env, 15}, {kVcoDecay, D(0.02f)}, OSC2(1700, 1, 25), {kSeqMod, 1},
                     FILTER(1, 400, 30, 0, 0.1f), {kVcaDecay, D(0.05f)}, VEL(0, 0, 0, 90, 0, 0, 100, 0)}},
        {"COWBELL", {OSC1(545, 1, 60), OSC2(815, 1, 60), {kSeqMod, 1}, FILTER(0, 2500, 40, 20, 0.1f), {kVcaDecay, D(0.3f)},
                     VEL(100, 0, 60, 100, 0, 60, 100, 0)}},
        {"CONGAS", {OSC1(200, 0, 80), {kV1Env, 18}, {kVcoDecay, D(0.03f)}, FILTER(0, 1500, 35, 25, 0.1f), {kVcaDecay, D(0.3f)},
                    SEMI(0, 0, 7, 0, 0, 7, 5, 0), VEL(100, 0, 70, 60, 0, 90, 80, 0)}},
        {"WOOD BLOCK", {OSC1(900, 0, 70), FILTER(0, 1200, 70, 40, 0.04f), {kVcaDecay, D(0.12f)},
                        SEMI(0, 5, 0, 7, 0, 5, 12, 0), VEL(100, 60, 0, 80, 0, 70, 90, 0)}},
        {"FM TOMS", {OSC1(110, 0, 70), {kV1Env, 30}, {kVcoDecay, D(0.15f)}, OSC2(160, 0, 40), {kFm, 20},
                     FILTER(0, 2000, 20, 30, 0.2f), {kVcaDecay, D(0.35f)}, SEMI(0, 0, -5, 0, 0, -5, 3, -9),
                     VEL(100, 0, 80, 0, 90, 60, 0, 70)}},
        {"ELECTRO TOMS", {OSC1(90, 0, 80), {kV1Env, 50}, {kVcoDecay, D(0.2f)}, OSC2(91, 1, 20), FILTER(0, 1200, 25, 30, 0.2f),
                          {kVcaDecay, D(0.45f)}, SEMI(12, 0, 7, 0, 5, 0, 0, -5), VEL(100, 0, 90, 0, 80, 0, 70, 60)}},
        {"SHAKER", {{kV1Level, 0}, {kNoise, 100}, {kSeqMod, 1}, FILTER(1, 5000, 10, 0, 0.1f), {kVcaDecay, D(0.09f)},
                    VEL(100, 50, 70, 50, 100, 50, 70, 50)}},
        {"DRUM KIT", {OSC1(55, 0, 85), {kV1Env, 40}, {kVcoDecay, D(0.06f)}, FILTER(0, 1800, 10, 30, 0.1f), {kVcaDecay, D(0.4f)},
                      {kRange, 1}, PIT(-20, 0, 0, 0, 90, 0, -20, 90), VEL(100, 0, 0, 0, 100, 0, 70, 40),
                      CABLE(0, SrcPitch, DstVcaDecay, -50), CABLE(1, SrcPitch, DstNoiseLvl, 100)}},
        {"METAL HITS", {OSC1(180, 1, 0), OSC2(520, 1, 80), {kSync, 1}, {kV2Env, 40}, {kVcoDecay, D(0.08f)}, {kFm, 30},
                        {kSeqMod, 0}, FILTER(1, 800, 30, 0, 0.1f), {kVcaDecay, D(0.25f)}, {kRange, 1},
                        PIT(0, 29, 0, 50, -21, 0, 42, 13), VEL(100, 40, 70, 40, 100, 40, 70, 90)}},
        {"HP CLANG", {OSC1(310, 1, 60), OSC2(457, 1, 60), {kFm, 50}, {kSeqMod, 1}, FILTER(1, 1500, 60, 30, 0.1f),
                      {kVcaDecay, D(0.6f)}, VEL(100, 0, 0, 0, 0, 0, 80, 0)}},
        // ---- basses and sequences
        {"ACID STEPS", {OSC1(65.4f, 1, 80), FILTER(0, 250, 75, 55, 0.18f), {kVcaDecay, D(0.3f)},
                        SEMI(0, 0, 12, 0, 3, 0, 10, 7), VEL(100, 60, 90, 50, 100, 40, 80, 70)}},
        {"PLUCK BASS", {OSC1(65.4f, 1, 80), OSC2(65.7f, 1, 60), FILTER(0, 200, 30, 45, 0.12f), {kVcaDecay, D(0.25f)},
                        SEMI(0, 0, 0, 12, 0, 0, 7, 5), VEL(100, 0, 80, 60, 0, 90, 70, 0)}},
        {"RUBBER BASS", {OSC1(55, 0, 85), {kV1Env, -15}, {kVcoDecay, D(0.15f)}, FILTER(0, 400, 50, 35, 0.15f),
                         {kVcaDecay, D(0.35f)}, SEMI(0, 0, 0, 7, 0, 0, 5, 12), VEL(100, 0, 70, 90, 0, 80, 60, 70)}},
        {"FM BASS", {OSC1(65.4f, 0, 60), OSC2(130.8f, 0, 50), {kFm, 35}, FILTER(0, 600, 20, 30, 0.2f), {kVcaDecay, D(0.3f)},
                     SEMI(0, 0, 12, 0, -2, 0, 10, 0), VEL(100, 0, 80, 0, 90, 0, 70, 60)}},
        {"DARK PULSE", {OSC1(41.2f, 1, 80), {kV1Env, 10}, {kVcoDecay, D(0.03f)}, OSC2(82.6f, 1, 40), {kSeqMod, 1},
                        FILTER(0, 150, 40, 40, 0.1f), {kVcaDecay, D(0.2f)}, VEL(100, 60, 100, 60, 100, 60, 100, 60)}},
        {"TECHNO STAB", {OSC1(130.8f, 1, 60), OSC2(196, 1, 60), {kSeqMod, 1}, FILTER(0, 500, 45, 50, 0.15f),
                         {kVcaDecay, D(0.25f)}, VEL(0, 0, 100, 0, 0, 0, 100, 0)}},
        {"SYNC SEQ", {OSC1(110, 1, 0), OSC2(300, 1, 80), {kSync, 1}, {kV2Env, 35}, {kVcoDecay, D(0.2f)},
                      FILTER(0, 2500, 30, 25, 0.2f), {kVcaDecay, D(0.3f)}, SEMI(0, 0, 3, 0, 7, 0, 5, 10),
                      VEL(100, 50, 80, 50, 100, 50, 80, 90)}},
        {"ARP BLIPS", {OSC1(523, 0, 70), OSC2(1046, 1, 20), FILTER(0, 3000, 20, 20, 0.1f), {kVcaDecay, D(0.12f)},
                       SEMI(0, 4, 7, 12, 7, 4, 0, -5), VEL(100, 70, 80, 70, 100, 70, 80, 60)}},
        {"MARIMBA", {OSC1(261.6f, 0, 80), OSC2(1046, 0, 15), FILTER(0, 2200, 15, 25, 0.15f), {kVcaDecay, D(0.45f)},
                     SEMI(0, 4, 7, 11, 12, 7, 4, 2), VEL(100, 60, 80, 60, 90, 60, 80, 50)}},
        {"BELL TONES", {OSC1(261.6f, 0, 50), OSC2(915.6f, 0, 50), {kFm, 45}, FILTER(0, 6000, 10, 20, 0.3f),
                        {kVcaDecay, D(1.5f)}, SEMI(0, 7, 12, 4, 0, 9, 7, 2), VEL(100, 0, 0, 80, 0, 0, 70, 0)}},
        // ---- the patch bay
        {"VELOCITY FM", {OSC1(130.8f, 0, 30), OSC2(196, 0, 70), FILTER(0, 3000, 20, 0, 0.1f), {kVcaDecay, D(0.3f)},
                         SEMI(0, 0, 7, 0, 5, 0, 3, 0), VEL(100, 30, 60, 20, 90, 40, 70, 10),
                         CABLE(0, SrcVel, DstFm, 100)}},
        {"TRILL HITS", {OSC1(7, 1, 0), OSC2(330, 0, 80), {kSeqMod, 0}, FILTER(0, 4000, 10, 0, 0.1f), {kVcaDecay, D(0.5f)},
                        VEL(100, 0, 0, 70, 0, 0, 90, 0), CABLE(0, SrcOsc1, DstOsc2Cv, 20)}},
        {"DECAY STEPS", {OSC1(100, 0, 80), {kV1Env, 30}, {kVcoDecay, D(0.05f)}, {kNoise, 20}, FILTER(0, 1500, 30, 30, 0.1f),
                         {kVcaDecay, D(0.2f)}, {kRange, 1}, PIT(-60, 40, -20, 80, -80, 20, 60, -40),
                         VEL(100, 70, 80, 60, 100, 50, 90, 70), CABLE(0, SrcPitch, DstVcaDecay, 100)}},
        {"DRUM ROLLS", {OSC1(8, 1, 0), OSC2(160, 0, 80), {kV2Env, 30}, {kVcoDecay, D(0.05f)}, {kSeqMod, 0}, {kNoise, 30},
                        FILTER(0, 1800, 30, 30, 0.1f), {kVcaDecay, D(0.08f)}, VEL(100, 0, 0, 60, 0, 0, 90, 30),
                        CABLE(0, SrcOsc1, DstTrig, 100)}},
        {"RAIN", {{kV1Level, 0}, {kNoise, 70}, {kNoiseColor, 1}, {kVcfMod, 60}, FILTER(0, 800, 85, 30, 0.05f),
                  {kVcaDecay, D(0.15f)}, PIT(30, -60, 80, -20, 50, -80, 10, 70), VEL(100, 60, 80, 40, 90, 70, 50, 80),
                  CABLE(0, SrcPitch, DstVcfMod, 100)}},
        // ---- effects
        {"LASER", {OSC1(200, 1, 70), {kV1Env, 90}, OSC2(203, 1, 40), {kV2Env, 90}, {kVcoDecay, D(0.25f)}, {kSeqMod, 1},
                   FILTER(0, 1500, 50, 40, 0.3f), {kVcaDecay, D(0.4f)}, VEL(100, 0, 0, 60, 0, 0, 80, 0)}},
        {"ROBOT TALK", {OSC1(90, 1, 50), OSC2(240, 1, 60), {kSync, 1}, {kV2Env, 30}, {kVcoDecay, D(0.3f)}, {kFm, 25},
                        FILTER(0, 700, 55, 45, 0.2f), {kVcaDecay, D(0.25f)}, {kRange, 1}, PIT(0, 40, -30, 60, 10, -50, 30, -10),
                        VEL(100, 80, 90, 70, 100, 60, 80, 90)}},
        {"NOISE SWEEPS", {{kV1Level, 0}, {kNoise, 100}, {kSeqMod, 1}, FILTER(0, 200, 60, 90, 0.6f), {kVcaDecay, D(0.6f)},
                          VEL(100, 0, 0, 0, 0, 0, 0, 0)}},
        {"SWELL", {OSC1(65.4f, 0, 70), OSC2(65.9f, 0, 70), {kVcaMode, 0}, {kSeqMod, 1}, FILTER(0, 300, 40, 40, 1.0f),
                   {kVcaDecay, D(2.5f)}, VEL(100, 0, 0, 0, 0, 0, 0, 0)}},
        // ---- the effect slots (1.1): POST effects ring on after the hit, PRE ones go through the filter and the VCA
        {"PLATE SNARE", {OSC1(190, 0, 60), {kV1Env, 25}, {kVcoDecay, D(0.05f)}, OSC2(330, 0, 25), {kSeqMod, 1}, {kNoise, 85},
                         FILTER(0, 3500, 15, 20, 0.12f), {kVcaDecay, D(0.22f)}, VEL(0, 0, 0, 0, 100, 0, 0, 25),
                         FX(0, FxPlate, 55, 45, 55, 1), FX(1, FxPlate, 55, 45, 55, 1)}},
        {"GATED KICK", {OSC1(45, 0, 85), {kV1Env, 45}, {kVcoDecay, D(0.06f)}, {kSeqMod, 1}, FILTER(0, 900, 10, 30, 0.15f),
                        {kVcaDecay, D(0.35f)}, VEL(100, 0, 0, 0, 100, 0, 0, 0), FX(0, FxGatedVerb, 45, 40, 45, 1)}},
        {"AMP KICK", {OSC1(42, 0, 85), {kV1Env, 55}, {kVcoDecay, D(0.08f)}, {kSeqMod, 1}, FILTER(0, 700, 15, 30, 0.2f),
                      {kVcaDecay, D(0.5f)}, VEL(100, 0, 0, 0, 100, 0, 70, 0), FX(0, FxAmp, 75, 55, 35, 0)}},
        {"DUB RIM", {OSC1(480, 0, 70), {kV1Env, 15}, {kVcoDecay, D(0.02f)}, OSC2(1700, 1, 25), {kSeqMod, 1},
                     FILTER(1, 400, 30, 0, 0.1f), {kVcaDecay, D(0.05f)}, VEL(0, 0, 0, 90, 0, 0, 100, 0),
                     FX(0, FxDelay, 50, 62.5f, 55, 1)}},
        {"ROOM TOMS", {OSC1(110, 0, 70), {kV1Env, 30}, {kVcoDecay, D(0.15f)}, OSC2(160, 0, 40), {kFm, 20},
                       FILTER(0, 2000, 20, 30, 0.2f), {kVcaDecay, D(0.35f)}, SEMI(0, 0, -5, 0, 0, -5, 3, -9),
                       VEL(100, 0, 80, 0, 90, 60, 0, 70), FX(0, FxRoom, 40, 35, 50, 1), FX(1, FxRoom, 40, 35, 50, 1)}},
        {"SPACE TOMS", {OSC1(90, 0, 80), {kV1Env, 50}, {kVcoDecay, D(0.2f)}, OSC2(91, 1, 20), FILTER(0, 1200, 25, 30, 0.2f),
                        {kVcaDecay, D(0.45f)}, SEMI(12, 0, 7, 0, 5, 0, 0, -5), VEL(100, 0, 90, 0, 80, 0, 70, 60),
                        FX(0, FxDeepVerb, 45, 55, 45, 1)}},
        {"TAPE COWBELL", {OSC1(545, 1, 60), OSC2(815, 1, 60), {kSeqMod, 1}, FILTER(0, 2500, 40, 20, 0.1f), {kVcaDecay, D(0.3f)},
                          VEL(100, 0, 60, 100, 0, 60, 100, 0), FX(0, FxTapeEcho, 40, 45, 45, 1), FX(1, FxTapeEcho, 40, 45, 45, 1)}},
        {"OCTAVE METAL", {OSC1(180, 1, 0), OSC2(520, 1, 80), {kSync, 1}, {kV2Env, 40}, {kVcoDecay, D(0.08f)}, {kFm, 30},
                          {kSeqMod, 0}, FILTER(1, 800, 30, 0, 0.1f), {kVcaDecay, D(0.25f)}, {kRange, 1},
                          PIT(0, 29, 0, 50, -21, 0, 42, 13), VEL(100, 40, 70, 40, 100, 40, 70, 90), FX(1, FxDualPitch, 45, 100, 55, 1)}},
        {"CHORUS PLUCK", {OSC1(65.4f, 1, 80), OSC2(65.7f, 1, 60), FILTER(0, 200, 30, 45, 0.12f), {kVcaDecay, D(0.25f)},
                          SEMI(0, 0, 0, 12, 0, 0, 7, 5), VEL(100, 0, 80, 60, 0, 90, 70, 0),
                          FX(0, FxChorus, 60, 40, 60, 0), FX(1, FxEnsemble, 60, 40, 60, 0)}},
        {"PHASER ACID", {OSC1(65.4f, 1, 80), FILTER(0, 250, 75, 55, 0.18f), {kVcaDecay, D(0.3f)},
                         SEMI(0, 0, 12, 0, 3, 0, 10, 7), VEL(100, 60, 90, 50, 100, 40, 80, 70), FX(0, FxPhaser, 65, 30, 60, 0)}},
        {"ROTARY PULSE", {OSC1(41.2f, 1, 80), {kV1Env, 10}, {kVcoDecay, D(0.03f)}, OSC2(82.6f, 1, 40), {kSeqMod, 1},
                          FILTER(0, 150, 40, 40, 0.1f), {kVcaDecay, D(0.2f)}, VEL(100, 60, 100, 60, 100, 60, 100, 60),
                          FX(0, FxRotary, 60, 80, 40, 0), FX(1, FxRotary, 60, 80, 40, 0)}},
        {"CRUSHED BLIPS", {OSC1(523, 0, 70), OSC2(1046, 1, 20), FILTER(0, 3000, 20, 20, 0.1f), {kVcaDecay, D(0.12f)},
                           SEMI(0, 4, 7, 12, 7, 4, 0, -5), VEL(100, 70, 80, 70, 100, 70, 80, 60), FX(0, FxDecimator, 45, 45.8f, 40, 1)}},
        {"INIT", {}},
    };
    return progs;
}
#undef VEL
#undef PIT
#undef SEMI
#undef CABLE
#undef OSC1
#undef OSC2
#undef FILTER
#undef FX

const int kNumPrograms = 49;

class Anvil : public mpc::Plugin
{
public:
    Anvil() : mpc::Plugin(makeInfo())
    {
        std::vector<std::string> programs;
        for (const ProgramDef& p : factoryPrograms()) programs.push_back(p.name);
        if ((int)programs.size() != kNumPrograms) std::fprintf(stderr, "Anvil: %d programs, not %d\n", (int)programs.size(), kNumPrograms);

        auto add = [this](mpc::Param p, int expect) {
            units_[(size_t)expect] = p.unit;
            p.unit.clear();
            const int i = addParam(p);
            if (i != expect) std::fprintf(stderr, "Anvil: parameter %s at %d, not %d\n", p.id.c_str(), i, expect);
        };
        auto pct = [&](const char* id, const char* name, float def, int expect) {
            add(mpc::floatParam(id, name, 0.0f, 100.0f, def, "%", 0), expect);
        };
        auto bip = [&](const char* id, const char* name, float def, int expect) {
            add(mpc::floatParam(id, name, -100.0f, 100.0f, def, "%", 0), expect);
        };
        auto plugOnly = [](mpc::Param p) { p.automatable = false; return p; };
        const std::vector<std::string> shapes = {"Triangle", "Square"};

        add(mpc::floatParam("vco1_freq", "VCO1 Frequency", -5.0f, 5.0f, 0.0f, "oct", 2), kV1Freq);
        add(mpc::choiceParam("vco1_shape", "VCO1 Shape", shapes, ShTri), kV1Shape);
        bip("vco1_env", "VCO1 Envelope", 0, kV1Env);
        add(mpc::choiceParam("seq_pitch_mod", "Seq Pitch Mod", {"OSC 2", "Off", "OSC 1&2"}, SeqBoth), kSeqMod);
        pct("vco1_level", "VCO1 Level", 80, kV1Level);
        pct("vco_decay", "VCO EG Decay", 30, kVcoDecay);
        add(mpc::floatParam("vco2_freq", "VCO2 Frequency", -5.0f, 5.0f, 0.0f, "oct", 2), kV2Freq);
        add(mpc::choiceParam("vco2_shape", "VCO2 Shape", shapes, ShSquare), kV2Shape);
        bip("vco2_env", "VCO2 Envelope", 0, kV2Env);
        add(mpc::choiceParam("hard_sync", "Hard Sync", {"Off", "On"}, 0), kSync);
        pct("vco2_level", "VCO2 Level", 0, kV2Level);
        pct("fm_amount", "1-2 FM Amt", 0, kFm);
        add(mpc::choiceParam("noise_color", "Noise Color", {"White", "Pink"}, 0), kNoiseColor);
        pct("noise_level", "Noise/Ext", 0, kNoise);
        add(mpc::choiceParam("vca_mode", "VCA Mode", {"Slow", "Fast"}, 1), kVcaMode);
        pct("vca_decay", "VCA Decay", 50, kVcaDecay);
        pct("volume", "Volume", 70, kVolume);
        add(mpc::choiceParam("vcf_mode", "VCF Mode", {"LP", "HP"}, 0), kVcfMode);
        pct("cutoff", "Cutoff", 70, kCutoff);
        pct("resonance", "Resonance", 0, kRes);
        pct("vcf_decay", "VCF Decay", 40, kVcfDecay);
        bip("vcf_env", "VCF Envelope", 0, kVcfEnv);
        pct("vcf_mod", "Noise/VCF Mod", 0, kVcfMod);
        add(mpc::logParam("tempo", "Tempo", 10.0f, 10000.0f, 120.0f, "BPM", 0), kTempo);
        add(mpc::choiceParam("clock", "Clock", {"INT", "Notes", "MPC"}, ClockMpc), kClock);
        add(mpc::choiceParam("scale", "Scale", {"1/4", "1/8", "1/16", "1/32", "1/4T", "1/8T", "1/16T", "1/32T"}, 2), kScale);
        for (int i = 0; i < kSteps; ++i)
        {
            const std::string id = "pitch" + std::to_string(i + 1), nm = "Pitch " + std::to_string(i + 1);
            bip(id.c_str(), nm.c_str(), 0, kPitch1 + i);
        }
        for (int i = 0; i < kSteps; ++i)
        {
            const std::string id = "vel" + std::to_string(i + 1), nm = "Vel " + std::to_string(i + 1);
            pct(id.c_str(), nm.c_str(), 70, kVel1 + i);
        }
        add(plugOnly(mpc::boolParam("trigger", "Trigger", false)), kTrigger);
        add(plugOnly(mpc::boolParam("run", "Play/Stop", true)), kRun);
        add(plugOnly(mpc::boolParam("advance", "Advance", false)), kAdvance);
        add(plugOnly(mpc::choiceParam("step", "Step", {"1", "2", "3", "4", "5", "6", "7", "8"}, 0)), kStepView);
        const std::vector<std::string> srcs = {"Off", "OSC 1", "OSC 2", "OSC EG", "Trigger", "Velocity", "Pitch", "VCF EG", "VCA", "VCA EG"};
        const std::vector<std::string> dsts = {"Off", "OSC1 CV", "OSC2 CV", "OSC Decay", "Adv/Clock", "Trigger", "Velocity", "Noise Level",
                                               "1-2 FM Amt", "Ext Audio", "Tempo", "Play/Stop", "VCF Mod", "VCF Decay", "VCA CV", "VCA Decay"};
        for (int c = 0; c < kCables; ++c)
        {
            const std::string n = std::to_string(c + 1);
            add(mpc::choiceParam(("cable" + n + "_src").c_str(), ("Cable " + n + " From").c_str(), srcs, 0), kCable1 + 3 * c);
            add(mpc::choiceParam(("cable" + n + "_dst").c_str(), ("Cable " + n + " To").c_str(), dsts, 0), kCable1 + 3 * c + 1);
            add(mpc::floatParam(("cable" + n + "_amt").c_str(), ("Cable " + n + " Amount").c_str(), -100.0f, 100.0f, 100.0f, "%", 0),
                kCable1 + 3 * c + 2);
        }
        add(mpc::choiceParam("note_mode", "Note Mode", {"Play", "Steps"}, 0), kNoteMode);
        add(mpc::choiceParam("pitch_range", "Pitch Range", {"5 Oct", "2 Oct", "1 Oct"}, 0), kRange);
        add(mpc::choiceParam("quantize", "Quantize", {"Off", "Semitones"}, 0), kQuantize);
        add(mpc::choiceParam("length", "Length", {"1", "2", "3", "4", "5", "6", "7", "8"}, 7), kLength);
        add(mpc::choiceParam("vco_reset", "VCO Reset", {"Free", "Reset"}, 0), kVcoReset);
        add(mpc::choiceParam("program", "Program", programs, 0), kProgram);
        add(plugOnly(mpc::choiceParam("program_view", "Program View", programs, 0)), kProgramView);
        std::vector<std::string> fxNames;
        for (int t = 0; t < anvfx::kNumFx; ++t) fxNames.push_back(anvfx::fxNames()[t]);
        for (int k = 0; k < 2; ++k)
        {
            const std::string id = "fx" + std::to_string(k + 1), nm = "VCO" + std::to_string(k + 1) + " FX";
            add(mpc::choiceParam((id + "_type").c_str(), (nm + " Type").c_str(), fxNames, 0), fxParam(k, kFxType));
            pct((id + "_mix").c_str(), (nm + " Mix").c_str(), 30, fxParam(k, kFxMix));
            pct((id + "_p1").c_str(), (nm + " Param 1").c_str(), 50, fxParam(k, kFxP1));
            pct((id + "_p2").c_str(), (nm + " Param 2").c_str(), 50, fxParam(k, kFxP2));
            add(mpc::choiceParam((id + "_place").c_str(), (nm + " Place").c_str(), {"Pre", "Post"}, 1), fxParam(k, kFxPlace));
        }

        for (int i = 0; i < kNumParams; ++i) defaults_[(size_t)i] = param(i).def;
        int k = 0;
        for (const ProgramDef& d : factoryPrograms())
        {
            std::array<float, kNumParams> v = defaults_;
            for (const Set& s : d.sets) v[(size_t)s.p] = s.v;
            if (k < (int)(sizeof(kProgramVolume) / sizeof(kProgramVolume[0])) && kProgramVolume[k] >= 0.0f) v[kVolume] = kProgramVolume[k];
            v[kProgram] = (float)k;
            programValues_.push_back(v);
            addProgram(d.name, {});
            ++k;
        }
        for (int i = 0; i < kNumParams; ++i)
            if (i != kProgramView) setNormalised(i, param(i).toNormalised(programValues_[0][(size_t)i]));
        buildCcMap();
        built_ = true;
        trace_.start([this](int i) { return i >= 0 && i < numParams() ? param(i).name : std::string(); });
    }
    ~Anvil() override { trace_.stop(); }

    void prepare(double sampleRate, int maxBlockSize) override
    {
        sr_ = sampleRate;
        scratchR_.assign((size_t)std::max(1, maxBlockSize), 0.0f);
        engine_.prepare(sampleRate);
    }

    void reset() override { engine_.reset(); }

    void process(mpc::ProcessContext& ctx) override
    {
        inAudio_ = true;
        tellHost();
        const int n = ctx.numFrames;
        if (ctx.numOutputs < 1 || ctx.outputs[0] == nullptr) { inAudio_ = false; return; }
        Settings st = settings();
        Seq q = sequence(ctx);
        // the tempo delays follow TEMPO on the INT clock, else the MPC's tempo
        engine_.setupFx(st, q.clock == ClockInt ? (double)q.bpm : q.ppqPerSample * 60.0 * sr_, n);
        mirroring_.fetch_add(1, std::memory_order_relaxed);
        // the sequencer's keys and PLAY/STOP, between blocks
        const bool run = getBool(kRun);
        if (run != runShown_) { engine_.setRun(run, q); runShown_ = run; }
        const uint32_t keys = keys_.exchange(0, std::memory_order_relaxed);
        if (keys & 1u) { engine_.triggerStep(q); mirror(kTrigger, 0.0f, true); }
        if (keys & 2u) { engine_.advance(q); mirror(kAdvance, 0.0f, true); }

        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
        if (!outR && (int)scratchR_.size() < n) scratchR_.resize((size_t)n);   // a mono host: the right side goes here
        const double ppq0 = q.ppq;
        int pos = 0;
        for (int e = 0; e <= ctx.numMidiEvents; ++e)
        {
            const int at = e < ctx.numMidiEvents ? mpc::clamp(ctx.midi[e].sampleOffset, pos, n) : n;
            if (ccMoved_) { ccMoved_ = false; st = settings(); }   // (a CC moved a control)
            if (at > pos)
            {
                q.ppq = ppq0 + q.ppqPerSample * pos;
                engine_.render(st, q, outL + pos, (outR ? outR : scratchR_.data()) + pos, at - pos);
            }
            pos = at;
            if (e < ctx.numMidiEvents) { q.ppq = ppq0 + q.ppqPerSample * pos; midi(ctx.midi[e], q); }
        }
        float* outB = outR ? outR : scratchR_.data();
        for (int i = 0; i < n; ++i)
            if (!std::isfinite(outL[i]) || !std::isfinite(outB[i]))
            {
                engine_.reset();
                std::memset(outL, 0, sizeof(float) * (size_t)n);
                std::memset(outB, 0, sizeof(float) * (size_t)n);
                break;
            }
        if (!outR)
            for (int i = 0; i < n; ++i) outL[i] = 0.5f * (outL[i] + outB[i]);   // one output: both sides

        // what the panel shows: the step's light (at most every 30 ms), PLAY/STOP after a patched PLAY/STOP input
        sinceStep_ += n;
        if (engine_.step() != getInt(kStepView) && sinceStep_ >= (int)(0.03 * sr_))
        {
            mirror(kStepView, (float)engine_.step() / (float)(kSteps - 1), true);
            sinceStep_ = 0;
        }
        if (engine_.running() != getBool(kRun))
        {
            mirror(kRun, engine_.running() ? 1.0f : 0.0f, true);
            runShown_ = engine_.running();
        }
        mirroring_.fetch_sub(1, std::memory_order_relaxed);
        tellHost();
        inAudio_ = false;
    }

    bool formatValue(int index, float plain, std::string& out) override
    {
        char b[32];
        auto hz = [&](float f) {
            if (f >= 1000.0f) std::snprintf(b, sizeof b, "%.2f kHz", f / 1000.0f);
            else if (f >= 100.0f) std::snprintf(b, sizeof b, "%.0f Hz", f);
            else if (f >= 10.0f) std::snprintf(b, sizeof b, "%.1f Hz", f);
            else std::snprintf(b, sizeof b, "%.2f Hz", f);
            out = b;
        };
        auto time = [&](float s) {
            if (s < 1.0f) std::snprintf(b, sizeof b, "%.0f ms", s * 1000.0f);
            else std::snprintf(b, sizeof b, "%.2f s", s);
            out = b;
        };
        if (index >= kPitch1 && index < kPitch1 + kSteps)
        {
            const float oct = plain * 0.01f * kRangeOct[mpc::clamp(getInt(kRange), 0, 2)];
            if (getInt(kQuantize) == 1) std::snprintf(b, sizeof b, "%+.0f st", std::round(oct * 12.0f));
            else std::snprintf(b, sizeof b, "%+.2f oct", oct);
            out = b;
            return true;
        }
        if (index >= kFxBase && index < kNumParams && ((index - kFxBase) % 5 == kFxP1 || (index - kFxBase) % 5 == kFxP2))
        {
            const int slot = (index - kFxBase) / 5;
            anvfx::fxParamText(getInt(fxParam(slot, kFxType)), (index - kFxBase) % 5 - kFxP1, plain * 0.01f, b, sizeof b);
            out = b;
            return true;
        }
        switch (index)
        {
            case kV1Freq: case kV2Freq: hz(kBaseHz * std::exp2(plain)); return true;
            case kCutoff: hz(cutoffHz(plain * 0.01f)); return true;
            case kVcoDecay: case kVcfDecay: case kVcaDecay: time(decayTime(plain * 0.01f)); return true;
            case kTempo: std::snprintf(b, sizeof b, "%.0f BPM", plain); out = b; return true;
            default: break;
        }
        const mpc::Param& p = param(index);
        const std::string& u = units_[(size_t)index];
        if (u.empty() || p.kind == mpc::Param::Kind::Choice || p.kind == mpc::Param::Kind::Bool) return false;
        out = p.display(plain) + (u == "%" ? "%" : " " + u);
        return true;
    }

    // What the host changes, the plugin answers: a choice to its part of the knob's turn; a program loads.
    void parameterChanged(int index, float /*plain*/) override
    {
        if (!built_ || index < 0 || index >= kNumParams || index == kProgramView || index == kStepView) return;
        const bool own = mirroring_.load(std::memory_order_relaxed) > 0 && !ccSet_;
        trace_.add(own ? mttrace::OwnSet : mttrace::HostSet, index, getNormalised(index), inAudio_);
        if (own) return;
        mirroring_.fetch_add(1, std::memory_order_relaxed);
        const int steps = stepsOf(index);
        int k = -1;
        if (steps >= 2)
        {
            k = zone(getNormalised(index), steps);
            mirror(index, (float)k / (float)(steps - 1), false);
        }
        if (index == kProgram) applyProgram(k);
        if (index == kRange || index == kQuantize)
            for (int i = 0; i < kSteps; ++i) notify(kPitch1 + i);           // the steps show octaves or semitones
        if (index >= kFxBase && index < kNumParams && (index - kFxBase) % 5 == kFxType)
        {
            notify(index + kFxP1);                                           // a new type: its parameters read anew
            notify(index + kFxP2);
        }
        if (index == kTrigger && k == 1) keys_.fetch_or(1u, std::memory_order_relaxed);
        if (index == kAdvance && k == 1) keys_.fetch_or(2u, std::memory_order_relaxed);
        mirroring_.fetch_sub(1, std::memory_order_relaxed);
    }

    // ------------------------------------------------------------------ used by the dispatcher below
    void selectProgram(int i)
    {
        if (i < 0 || i >= kNumPrograms) return;
        const bool skip = skipSameProgram_ && i == programIndex();
        skipSameProgram_ = false;
        if (skip) return;
        mirroring_.fetch_add(1, std::memory_order_relaxed);
        mirror(kProgram, (float)i / (float)(kNumPrograms - 1), true);
        applyProgram(i);
        mirroring_.fetch_sub(1, std::memory_order_relaxed);
        trace_.add(mttrace::Program, -1, (float)i, inAudio_);
    }
    int programIndex() const { return mpc::clamp(getInt(kProgram), 0, kNumPrograms - 1); }
    const char* programNameOf(int i) const
    {
        const auto& p = factoryPrograms();
        return (i >= 0 && i < (int)p.size()) ? p[(size_t)i].name : "";
    }
    void beginLoad() { mirroring_.fetch_add(1, std::memory_order_relaxed); }
    void endLoad()
    {
        mirroring_.fetch_sub(1, std::memory_order_relaxed);
        skipSameProgram_ = true;
    }

private:
    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name = "Anvil";
        info.vendor = "Stephane Schmitz";                  // = plugin.json "manufacturer"
        info.uniqueId = MPC_FOURCC('S', 'k', 'A', 'V');    // = plugin.json "uid"
        info.version = 1200;
        info.isInstrument = true;
        info.numInputs = 0;
        info.numOutputs = 2;
        info.tailSamples = 44100 * 10;                     // the longest decay
        return info;
    }

    static int zone(float v, int n) { return mpc::clamp((int)(v * (float)n), 0, n - 1); }

    int stepsOf(int t) const
    {
        const mpc::Param& p = param(t);
        if (p.kind == mpc::Param::Kind::Choice) return (int)p.choices.size();
        if (p.kind == mpc::Param::Kind::Bool) return 2;
        return 0;
    }

    Settings settings() const
    {
        Settings s;
        auto pc = [this](int i) { return get(i) * 0.01f; };
        s.f1Oct = get(kV1Freq); s.f2Oct = get(kV2Freq);
        s.shape1 = getInt(kV1Shape); s.shape2 = getInt(kV2Shape);
        s.env1 = pc(kV1Env); s.env2 = pc(kV2Env);
        s.seqMod = getInt(kSeqMod);
        s.lvl1 = pc(kV1Level); s.lvl2 = pc(kV2Level);
        s.vcoDecay = pc(kVcoDecay);
        s.sync = getInt(kSync) == 1;
        s.fm = pc(kFm);
        s.pink = getInt(kNoiseColor) == 1;
        s.noise = pc(kNoise);
        s.fast = getInt(kVcaMode) == 1;
        s.vcaDecay = pc(kVcaDecay); s.volume = pc(kVolume);
        s.hp = getInt(kVcfMode) == 1;
        s.cutoff = pc(kCutoff); s.res = pc(kRes); s.vcfDecay = pc(kVcfDecay); s.vcfEnv = pc(kVcfEnv); s.vcfMod = pc(kVcfMod);
        s.rangeOct = kRangeOct[mpc::clamp(getInt(kRange), 0, 2)];
        s.quantize = getInt(kQuantize) == 1;
        s.vcoReset = getInt(kVcoReset) == 1;
        for (int c = 0; c < kCables; ++c)
        {
            s.cableSrc[c] = getInt(kCable1 + 3 * c);
            s.cableDst[c] = getInt(kCable1 + 3 * c + 1);
            s.cableAmt[c] = pc(kCable1 + 3 * c + 2);
        }
        for (int k = 0; k < 2; ++k)
        {
            s.fxType[k] = mpc::clamp(getInt(fxParam(k, kFxType)), 0, anvfx::kNumFx - 1);
            s.fxMix[k] = pc(fxParam(k, kFxMix));
            s.fxP1[k] = pc(fxParam(k, kFxP1));
            s.fxP2[k] = pc(fxParam(k, kFxP2));
            s.fxPost[k] = getInt(fxParam(k, kFxPlace)) == 1;
        }
        return s;
    }

    Seq sequence(const mpc::ProcessContext& ctx) const
    {
        Seq q;
        q.clock = getInt(kClock);
        q.bpm = get(kTempo);
        q.stepQuarters = kScaleQuarters[mpc::clamp(getInt(kScale), 0, 7)];
        q.length = getInt(kLength) + 1;
        for (int i = 0; i < kSteps; ++i) { q.pitch[i] = get(kPitch1 + i) * 0.01f; q.vel[i] = get(kVel1 + i) * 0.01f; }
        const mpc::Transport& t = ctx.transport;
        q.playing = t.valid && t.playing;
        q.ppqValid = t.valid && t.ppqValid;
        q.ppq = t.ppqPos;
        const double bpm = t.tempoValid && t.bpm > 1.0 ? t.bpm : 120.0;
        q.ppqPerSample = bpm / 60.0 / sr_;
        return q;
    }

    // MIDI CC -> control, by the control's name (README: "MIDI controllers"). The standard "sound controller" numbers
    // where one fits, the rest on numbers the MIDI spec leaves undefined or general purpose. CCs the plugin handles
    // itself (mod wheel, sustain, expression ...) are not in the map. Keep README.md's table in step.
    struct CcMap { int cc; const char* name; };
    static const CcMap* ccMap(int& n)
    {
        static const CcMap map[] = {
            {2, "Note Mode"},
            {3, "VCO1 Frequency"},
            {4, "Pitch Range"},
            {7, "Volume"},
            {8, "Quantize"},
            {9, "VCO1 Shape"},
            {10, "Length"},
            {12, "VCO Reset"},
            {14, "VCO1 Envelope"},
            {15, "Seq Pitch Mod"},
            {16, "VCO1 Level"},
            {17, "VCO EG Decay"},
            {18, "VCO2 Frequency"},
            {19, "VCO2 Shape"},
            {20, "VCO2 Envelope"},
            {21, "Hard Sync"},
            {22, "VCO2 Level"},
            {23, "1-2 FM Amt"},
            {24, "Noise Color"},
            {25, "Noise/Ext"},
            {26, "VCA Mode"},
            {27, "VCF Mode"},
            {28, "VCF Envelope"},
            {29, "Noise/VCF Mod"},
            {30, "Tempo"},
            {31, "Clock"},
            {71, "Resonance"},
            {72, "VCF Decay"},
            {74, "Cutoff"},
            {75, "VCA Decay"},
            {80, "Scale"},
            {81, "Pitch 1"},
            {82, "Pitch 2"},
            {83, "Pitch 3"},
            {85, "Pitch 4"},
            {86, "Pitch 5"},
            {87, "Pitch 6"},
            {89, "Pitch 7"},
            {90, "Pitch 8"},
            {91, "VCO1 FX Mix"},
            {92, "VCO2 FX Mix"},
            {102, "Vel 1"},
            {103, "Vel 2"},
            {104, "Vel 3"},
            {105, "Vel 4"},
            {106, "Vel 5"},
            {107, "Vel 6"},
            {108, "Vel 7"},
            {109, "Vel 8"},
            {110, "Cable 1 Amount"},
            {111, "Cable 2 Amount"},
            {112, "Cable 3 Amount"},
            {113, "Cable 4 Amount"},
            {114, "Cable 5 Amount"},
            {115, "Cable 6 Amount"},
            {116, "VCO1 FX Param 1"},
            {117, "VCO1 FX Param 2"},
            {118, "VCO2 FX Param 1"},
            {119, "VCO2 FX Param 2"}
        };
        n = (int)(sizeof(map) / sizeof(map[0]));
        return map;
    }
    void buildCcMap()
    {
        ccParam_.fill(-1);
        int n = 0;
        const CcMap* map = ccMap(n);
        for (int k = 0; k < n; ++k)
        {
            for (int i = 0; i < numParams(); ++i)
                if (param(i).name == map[k].name) { ccParam_[(size_t)map[k].cc] = (short)i; break; }
            if (ccParam_[(size_t)map[k].cc] < 0) std::fprintf(stderr, "CC %d: no parameter \"%s\"\n", map[k].cc, map[k].name);
        }
    }

    // A controller moves its control (and the host's screen with it); a switch takes its position from an equal part
    // of 0..127. True if one moved.
    bool controlChange(int cc, int value)
    {
        if (cc < 0 || cc > 127 || ccParam_[(size_t)cc] < 0) return false;
        const int i = ccParam_[(size_t)cc], steps = stepsOf(i);
        const float x = (float)mpc::clamp(value, 0, 127) / 127.0f;
        ccSet_ = true;                       // parameterChanged() treats it as a change from the host: switches snap, readouts follow
        setNormalised(i, steps >= 2 ? (float)zone(x, steps) / (float)(steps - 1) : x);
        ccSet_ = false;
        notify(i);
        ccMoved_ = true;
        return true;
    }

    void midi(const mpc::MidiEvent& m, const Seq& q)
    {
        if (m.isController() && controlChange(m.controller(), m.controllerValue())) return;
        if (m.isNoteOn())
        {
            const float vel = (float)m.velocity() / 127.0f;
            if (getInt(kClock) == ClockNotes) { engine_.setTranspose(0.0f); engine_.advance(q, vel); }
            else if (getInt(kNoteMode) == 1) engine_.playStep(((m.note() - 36) % kSteps + kSteps) % kSteps, q, vel);
            else engine_.playNote((float)(m.note() - 60), vel);
        }
        else if (m.isProgramChange()) selectProgram(m.data[1]);
    }

    // program k's values to every parameter but the program itself and the sequencer's state, told to the host
    void applyProgram(int k)
    {
        if (k < 0 || k >= (int)programValues_.size()) return;
        const auto& v = programValues_[(size_t)k];
        for (int i = 0; i < kNumParams; ++i)
        {
            if (i == kProgram || i == kProgramView || i == kTrigger || i == kRun || i == kAdvance || i == kStepView ||
                i == kClock || i == kNoteMode)
                continue;
            mirror(i, param(i).toNormalised(v[(size_t)i]), true);
        }
        mirror(kProgramView, (float)k / (float)(kNumPrograms - 1), true);
        engine_.setTranspose(0.0f);
    }

    void notify(int i) { notify_[(size_t)(i >> 5)].fetch_or(1u << (i & 31), std::memory_order_relaxed); }
    void mirror(int i, float n, bool tell)
    {
        if (std::fabs(getNormalised(i) - n) < 1e-6f) return;
        setNormalised(i, n);
        if (tell) notify(i);
    }
    void tellHost()
    {
        for (int w = 0; w < (int)notify_.size(); ++w)
            for (uint32_t bits = notify_[(size_t)w].exchange(0, std::memory_order_relaxed); bits != 0; bits &= bits - 1)
            {
                const int i = w * 32 + __builtin_ctz(bits);
                trace_.add(mttrace::Automate, i, getNormalised(i), true);
                notifyHostParameterChanged(i);
            }
    }

    Engine engine_;
    double sr_ = 44100.0;
    std::array<float, kNumParams> defaults_{};
    std::vector<float> scratchR_;
    std::array<std::string, kNumParams> units_{};
    std::vector<std::array<float, kNumParams>> programValues_;
    bool built_ = false, skipSameProgram_ = false, inAudio_ = false, runShown_ = true;
    int sinceStep_ = 0;
    std::atomic<int> mirroring_{0};
    std::array<short, 128> ccParam_{};
    bool ccMoved_ = false, ccSet_ = false;                 // a CC moved a control: the block's settings are read again
    std::atomic<uint32_t> keys_{0};
    std::array<std::atomic<uint32_t>, (kNumParams + 31) / 32> notify_{};
    mttrace::Trace trace_;
};

}  // namespace

// ---------------------------------------------------------------------------------------------
// Entry point. The framework's dispatcher does everything but: a program is a factory program of the PROGRAM
// parameter (the values it sets are told to the host), and a project's state loads with nothing following until
// it is all in.
// ---------------------------------------------------------------------------------------------
static VstIntPtr anvilDispatcher(AEffect* e, VstInt32 opcode, VstInt32 index, VstIntPtr value, void* ptr, float opt)
{
    Anvil* p = static_cast<Anvil*>(static_cast<mpc::Plugin*>(e->object));
    if (p != nullptr)
    {
        switch (opcode)
        {
            case effSetProgram:
                p->selectProgram((int)value);
                return 0;
            case effGetProgram:
                return p->programIndex();
            case effGetProgramName:
                mpc::copyString(static_cast<char*>(ptr), kVstMaxProgNameLen + 1, p->programNameOf(p->programIndex()));
                return 0;
            case effSetChunk:
            {
                p->beginLoad();
                const VstIntPtr r = mpc::detail::dispatcher(e, opcode, index, value, ptr, opt);
                p->endLoad();
                return r;
            }
            default:
                break;
        }
    }
    return mpc::detail::dispatcher(e, opcode, index, value, ptr, opt);
}

extern "C" MPC_EXPORT AEffect* VSTPluginMain(audioMasterCallback host)
{
    if (host != nullptr && host(nullptr, audioMasterVersion, 0, 0, nullptr, 0.0f) == 0) return nullptr;
    AEffect* e = mpc::detail::createEffect(new Anvil(), host);
    if (e != nullptr) e->dispatcher = &anvilDispatcher;
    return e;
}
