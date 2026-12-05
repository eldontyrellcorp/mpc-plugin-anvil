// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Stephane Schmitz
//
// Anvil's sound: an analogue-style percussion voice and its eight-step sequencer, all original code.
//
//   VCO 1 ─ FX 1 (PRE) ─┐                         ┌─ VCF EG (decay) ─┐
//   VCO 2 ─ FX 2 (PRE) ─┼─ mixer (drives) ─ 4-pole ladder (LP / HP) ─ VCA (decay) ─ + ─ volume ─ out
//            FX 1 and FX 2 (POST): each VCO at its LEVEL, through the VCA's gain, to its effect; the return ─┘
//   noise ─┘        ▲ 1-2 FM, sync    ▲ noise / VCF mod            ▲ VCA EG
//   VCO EG (decay) ─ both VCOs' pitch, each with its own bipolar depth
//   the sequencer: eight steps, each a pitch and a velocity; the velocity scales the three envelopes
//   the patch bay: six cables from the nine outputs to the fifteen inputs (control voltages in volts)
//
// The voice runs at twice the sample rate (a half-band filter brings it down): the oscillators are band-limited
// (polyBLEP for the square's edges and for sync, polyBLAMP for the triangle's corners), the ladder saturates
// at its input (a tanh-like curve) so its resonance sings and self-oscillates without blowing up.
//
// Each VCO has an effect slot (Noema's 38 types, fx.h), at twice the rate too. PRE: an insert between the VCO and the
// mixer, so the filter and the VCA shape it. POST: a send of the VCO (times the VCA's gain) whose return joins after the
// VCA at the VCO's LEVEL, so reverb and delay tails ring on past the hit; a blending type's MIX moves the VCO from the
// filter to the effect (the reverbs and delays add to it, as on Noema). The effects are stereo: while a PRE slot plays,
// the mixer, the ladder and the VCA run twice (left and right); otherwise once, the right copying the left's state.
#pragma once

#include "fx.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

namespace anvil {

constexpr float kPi = 3.14159265358979f;
constexpr float kBaseHz = 130.8128f;            // FREQUENCY at 12 o'clock: C3

enum Shape { ShTri = 0, ShSquare = 1 };
enum SeqMod { SeqOsc2 = 0, SeqOff = 1, SeqBoth = 2 };
enum Clock { ClockInt = 0, ClockNotes = 1, ClockMpc = 2 };
enum Src { SrcOff = 0, SrcOsc1, SrcOsc2, SrcOscEg, SrcTrig, SrcVel, SrcPitch, SrcVcfEg, SrcVca, SrcVcaEg, kNumSrc };
enum Dst
{
    DstOff = 0, DstOsc1Cv, DstOsc2Cv, DstOscDecay, DstAdv, DstTrig, DstVel, DstNoiseLvl,
    DstFm, DstExt, DstTempo, DstPlay, DstVcfMod, DstVcfDecay, DstVcaCv, DstVcaDecay, kNumDst
};
constexpr int kCables = 6;
constexpr int kSteps = 8;

// a decay knob's time to -60 dB: 4 ms .. 8.2 s
inline float decayTime(float x) { return 0.004f * std::exp2(11.0f * std::max(0.0f, std::min(1.0f, x))); }
// a bipolar envelope depth (-1..1) in octaves: fine near the middle, up to `range` at the ends
inline float depthOct(float x, float range) { return range * x * (0.35f + 0.65f * std::fabs(x)); }
inline float cutoffHz(float x) { return 20.0f * std::pow(1000.0f, std::max(0.0f, std::min(1.0f, x))); }

// tanh's Padé approximant, exact at +-3 and flat beyond
inline float sat(float x)
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// tanh with first-order antiderivative anti-aliasing (the mixer's drive): the mean of tanh between two samples
struct DriveAdaa
{
    double x1 = 0, f1 = 0;
    static double logcosh(double x)
    {
        const double a = std::fabs(x);
        return a + std::log1p(std::exp(-2.0 * a)) - 0.6931471805599453;
    }
    float tick(float xf)
    {
        const double x = xf, f = logcosh(x), d = x - x1;
        const double y = std::fabs(d) < 1e-5 ? std::tanh(0.5 * (x + x1)) : (f - f1) / d;
        x1 = x;
        f1 = f;
        return (float)y;
    }
};

struct Settings
{
    float f1Oct = 0, f2Oct = 0;                // FREQUENCY: octaves from C3
    int shape1 = ShTri, shape2 = ShSquare;
    float env1 = 0, env2 = 0;                  // ENVELOPE: -1..1
    int seqMod = SeqBoth;
    float lvl1 = 0.8f, lvl2 = 0.0f;
    float vcoDecay = 0.3f;
    bool sync = false;
    float fm = 0;
    bool pink = false;
    float noise = 0;
    bool fast = true;
    float vcaDecay = 0.5f, volume = 0.7f;
    bool hp = false;
    float cutoff = 0.7f, res = 0, vcfDecay = 0.4f, vcfEnv = 0, vcfMod = 0;
    float rangeOct = 5.0f;                     // a PITCH knob's reach either side
    bool quantize = false, vcoReset = false;
    int cableSrc[kCables] = {}, cableDst[kCables] = {};
    float cableAmt[kCables] = {};
    int fxType[2] = {0, 0};                    // each VCO's effect: its type (anvfx::FxType), MIX, P1, P2, PRE or POST
    float fxMix[2] = {0, 0}, fxP1[2] = {0.5f, 0.5f}, fxP2[2] = {0.5f, 0.5f};
    bool fxPost[2] = {true, true};
};

struct Seq
{
    int clock = ClockMpc;
    float bpm = 120.0f;                         // TEMPO (INT)
    double stepQuarters = 0.25;                 // SCALE: a step in quarter notes
    int length = kSteps;
    float pitch[kSteps] = {}, vel[kSteps] = {};
    bool playing = false, ppqValid = false;     // the MPC's transport
    double ppq = 0, ppqPerSample = 0;
};

// ------------------------------------------------------------------------------------------------- parts
struct Env
{
    float y = 0, peak = 0, attCoef = 0.5f, decCoef = 0.999f;
    bool attack = false;
    void trigger(float pk) { peak = pk; attack = pk > y; }
    float tick()
    {
        if (attack)
        {
            y += (peak * 1.3f - y) * attCoef;
            if (y >= peak) { y = peak; attack = false; }
        }
        else
        {
            y *= decCoef;
            if (y < 1e-6f) y = 0.0f;
        }
        return y;
    }
    void setAttack(float seconds, float fs) { attCoef = 1.0f - std::exp(-1.4663f / std::max(1.0f, seconds * fs)); }
    void setDecay(float seconds, float fs) { decCoef = std::exp(-6.9078f / std::max(1.0f, seconds * fs)); }
};

// the band-limited step's and ramp's residuals (the band-limited one minus the naive one), from a Kaiser-windowed
// sinc kernel of ANVIL_BLEP_Z samples either side, cut at 0.36 of the (oversampled) rate: flat to 20 kHz at twice the
// rate, -80 dB where an alias would come back into the audible band
#ifndef ANVIL_BLEP_Z
#define ANVIL_BLEP_Z 8
#endif
struct BlepTable
{
    static constexpr int Z = ANVIL_BLEP_Z, R = 128, N = 2 * Z * R + 1;
    float step[N + 1], ramp[N + 1];
    BlepTable()
    {
        const double fc = 0.36, beta = 8.0, pi = 3.14159265358979323846;
        auto i0 = [](double v) {
            double s = 1, t = 1;
            for (int k = 1; k < 40; ++k) { t *= (v / (2.0 * k)) * (v / (2.0 * k)); s += t; }
            return s;
        };
        std::vector<double> h((size_t)N);
        for (int i = 0; i < N; ++i)
        {
            const double t = (double)(i - Z * R) / R;
            const double x = 2.0 * fc * t;
            const double sinc = std::fabs(x) < 1e-12 ? 1.0 : std::sin(pi * x) / (pi * x);
            const double r = t / Z;
            h[(size_t)i] = 2.0 * fc * sinc * i0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0(beta);
        }
        // integrate (trapezoids) to the band-limited step, normalise it to 1; again to the band-limited ramp
        // (the naive step and ramp are taken away where they are used: their kink at 0 would spoil the interpolation)
        double acc = 0;
        std::vector<double> st((size_t)N);
        for (int i = 1; i < N; ++i) { acc += 0.5 * (h[(size_t)i - 1] + h[(size_t)i]) / R; st[(size_t)i] = acc; }
        double ra = 0;
        for (int i = 0; i < N; ++i)
        {
            st[(size_t)i] /= acc;
            if (i) ra += 0.5 * (st[(size_t)i - 1] + st[(size_t)i]) / R;
            step[i] = (float)st[(size_t)i];
            ramp[i] = (float)ra;
        }
        // the ramp ends at Z exactly (its residual is zero there)
        const double endErr = ra - Z;
        for (int i = 0; i < N; ++i) ramp[i] = (float)(ramp[i] - endErr * (double)i / (N - 1));
        step[N] = step[N - 1];
        ramp[N] = ramp[N - 1];
    }
    static const BlepTable& get() { static const BlepTable t; return t; }
};

// A band-limited oscillator: a triangle or a square from one phase. Its output is ANVIL_BLEP_Z - 1 samples late, so an
// edge between two samples is smoothed on both sides of it (a band-limited step for a jump, a band-limited ramp
// for a corner).
struct Osc
{
    static constexpr int Z = BlepTable::Z, L = 64, M = L - 1;        // L: a power of two over 2Z + 1
    double p = 0;
    float naive[L] = {}, corr[L] = {};
    int n = 0;                                                       // this sample's slot
    int shape = ShTri;
    static_assert((L & M) == 0, "the ring's size is a power of two");

    static float value(double p, int shape)
    {
        if (shape == ShSquare) return p < 0.5 ? 1.0f : -1.0f;
        return p < 0.5 ? (float)(4.0 * p - 1.0) : (float)(3.0 - 4.0 * p);
    }
    static float slope(double p, int shape) { return shape == ShSquare ? 0.0f : (p < 0.5 ? 4.0f : -4.0f); }

    // an edge d samples before this sample (0 <= d < 1): a jump J and a change of slope D (per sample)
    void event(float d, float J, float D)
    {
        const BlepTable& T = BlepTable::get();
        d = std::max(0.0f, std::min(0.999999f, d));
        for (int k = -Z + 1; k < Z; ++k)
        {
            const float t = (float)k + d;                            // this slot's time after the edge
            const float u = (t + (float)Z) * (float)BlepTable::R;
            const int i = (int)u;
            if (i < 0 || i >= BlepTable::N - 1) continue;
            const float fr = u - (float)i;
            const float st = T.step[i] + (T.step[i + 1] - T.step[i]) * fr - (t >= 0.0f ? 1.0f : 0.0f);
            const float rp = T.ramp[i] + (T.ramp[i + 1] - T.ramp[i]) * fr - std::max(0.0f, t);
            corr[(n + k) & M] += J * st + D * rp;
        }
    }
    // advance the phase by inc (dt per sample), the segment ending `end` samples before this sample
    void segment(double inc, float dt, float end)
    {
        const double a = p, b = p + inc;
        const bool sq = shape == ShSquare;
        if (a < 0.5 && b >= 0.5)
        {
            const float d = (float)((b - 0.5) / dt) + end;
            if (sq) event(d, -2.0f, 0.0f); else event(d, 0.0f, -8.0f * dt);
        }
        if (b >= 1.0)
        {
            const double c = b - 1.0;
            const float d = (float)(c / dt) + end;
            if (sq) event(d, 2.0f, 0.0f); else event(d, 0.0f, 8.0f * dt);
            p = c;
            if (c >= 0.5) { const float d2 = (float)((c - 0.5) / dt) + end; if (sq) event(d2, -2.0f, 0.0f); else event(d2, 0.0f, -8.0f * dt); }
        }
        else p = b;
    }
    // restart at phase 0, d samples before this sample (a sync or a reset): the jump and the change of slope
    void restart(float d, float dt)
    {
        const float before = value(p, shape), after = value(0.0, shape);
        const float D = (slope(0.0, shape) - slope(p, shape)) * dt;
        event(d, after - before, D);
        p = 0.0;
    }
    // one sample; wrapped: this oscillator passed phase 0 (d: how long ago, in samples)
    float tick(float dt, bool& wrapped, float& wrapAgo)
    {
        const double before = p;
        segment(dt, dt, 0.0f);
        wrapped = p < before;
        wrapAgo = wrapped ? (float)(p / dt) : 0.0f;
        return finish();
    }
    // one sample of a slave: the master restarted it wrapAgo samples before this sample
    float tickSynced(float dt, bool sync, float wrapAgo)
    {
        if (!sync) { segment(dt, dt, 0.0f); return finish(); }
        const float pre = std::max(0.0f, 1.0f - wrapAgo);
        segment((double)dt * pre, dt, wrapAgo);
        restart(wrapAgo, dt);
        segment((double)dt * wrapAgo, dt, 0.0f);
        return finish();
    }
    float finish()
    {
        naive[n & M] = value(p, shape);
        const int o = (n - Z + 1) & M;                                // the oldest slot no edge can reach any more
        const float out = naive[o] + corr[o];
        corr[o] = 0.0f;
        ++n;
        return out;
    }
    void setShape(int s)
    {
        if (s == shape) return;
        const float before = value(p, shape);
        shape = s;
        event(0.0f, value(p, shape) - before, 0.0f);
    }
};

// A four-pole ladder (zero-delay feedback, one-pole stages: Zavalishin's topology-preserving transform) as a
// low-pass or a high-pass. The feedback is solved linearly; the stages' input then saturates.
struct Ladder
{
    float s[4] = {0, 0, 0, 0};
    float tick(float x, float g, float k, bool hp)
    {
        float y;
        if (!hp)
        {
            const float G = g / (1.0f + g), b = 1.0f - G;
            const float S = G * G * G * b * s[0] + G * G * b * s[1] + G * b * s[2] + b * s[3];
            float u = (x - k * S) / (1.0f + k * G * G * G * G);
            u = sat(u);
            for (int i = 0; i < 4; ++i)
            {
                const float v = (u - s[i]) * G;
                const float lp = v + s[i];
                s[i] = lp + v;
                u = lp;
            }
            y = u;
        }
        else
        {
            const float H = 1.0f / (1.0f + g);
            const float S = -(H * H * H * H * s[0] + H * H * H * s[1] + H * H * s[2] + H * s[3]);
            float u = (x - k * S) / (1.0f + k * H * H * H * H);
            u = sat(u);
            for (int i = 0; i < 4; ++i)
            {
                const float hpo = (u - s[i]) * H;
                const float lp = g * hpo + s[i];
                s[i] = lp + g * hpo;
                u = hpo;
            }
            y = u;
        }
        for (float& v : s)
            if (std::fabs(v) < 1e-20f) v = 0.0f;
        return y * (1.0f + 0.45f * k);
    }
    void reset() { s[0] = s[1] = s[2] = s[3] = 0.0f; }
};

// the half-band low-pass that brings the voice from twice the rate down (a Kaiser-windowed sinc)
struct HalfBand
{
    static constexpr int kTaps = 95;
    float h[kTaps];
    float x[2 * kTaps] = {};
    int pos = 0;
    HalfBand()
    {
        const double beta = 7.5;
        auto i0 = [](double v) {
            double s = 1, t = 1;
            for (int k = 1; k < 30; ++k) { t *= (v / (2.0 * k)) * (v / (2.0 * k)); s += t; }
            return s;
        };
        const int M = kTaps - 1;
        double sum = 0;
        for (int n = 0; n < kTaps; ++n)
        {
            const double m = n - M / 2.0;
            const double sinc = m == 0 ? 0.5 : std::sin(3.14159265358979323846 * 0.5 * m) / (3.14159265358979323846 * m);
            const double r = 2.0 * n / M - 1.0;
            const double w = i0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / i0(beta);
            h[n] = (float)(sinc * w);
            sum += h[n];
        }
        for (float& v : h) v = (float)(v / sum);
    }
    void push(float v)
    {
        x[pos] = x[pos + kTaps] = v;
        if (++pos == kTaps) pos = 0;
    }
    float out() const
    {
        const float* w = x + pos;                  // oldest first
        float acc = h[kTaps / 2] * w[kTaps / 2];
        // the taps an odd number of samples from the centre (the others are zero)
        for (int n = (kTaps / 2) % 2 == 1 ? 0 : 1; n < kTaps / 2; n += 2) acc += h[n] * (w[n] + w[kTaps - 1 - n]);
        return acc;
    }
    void reset() { std::memset(x, 0, sizeof x); pos = 0; }
};

// ------------------------------------------------------------------------------------------------- the voice
class Engine
{
public:
    void prepare(double sampleRate)
    {
        sr_ = (float)sampleRate;
        fs_ = 2.0f * sr_;
        pitchEg_.setAttack(0.0003f, fs_);
        vcfEg_.setAttack(0.0005f, fs_);
        trigLen_ = (int)(0.005f * fs_);
        for (auto& f : fx_) f.prepare(fs_);
        reset();
    }
    void reset()
    {
        osc1_ = Osc();
        osc2_ = Osc();
        osc2_.shape = ShSquare;
        osc2_.p = 0.37;                           // the two free-running oscillators out of step
        pitchEg_.y = vcfEg_.y = vcaEg_.y = 0.0f;
        pitchEg_.attack = vcfEg_.attack = vcaEg_.attack = false;
        ladder_.reset();
        ladderR_.reset();
        drive_ = driveR_ = DriveAdaa();
        dec_.reset();
        decR_.reset();
        for (auto& f : fx_) f.reset();
        pink_.fill(0.0f);
        for (float& v : last_) v = 0.0f;
        for (float& v : dstV_) v = 0.0f;
        edgeHigh_.fill(false);
        trigLeft_ = 0;
        dcX_ = dcY_ = dcXR_ = dcYR_ = 0.0f;
        smoothed_ = false;
        intPhase_ = 0.0;
        mpcActive_ = false;
    }

    // ---- the sequencer's controls (from the plugin, between blocks)
    void setRun(bool on, const Seq& q)
    {
        if (on == running_) return;
        running_ = on;
        if (on && q.clock == ClockInt && !patchedAdv_)
        {
            intPhase_ = 0.0;
            fire(cur_, q);                          // it starts at the current step
        }
        if (!on) mpcActive_ = false;
    }
    bool running() const { return running_; }
    int step() const { return cur_; }
    void triggerStep(const Seq& q) { fire(cur_, q); }                 // TRIGGER: this step again
    void advance(const Seq& q, float velScale = 1.0f)                 // ADVANCE, a note in NOTES: the next step
    {
        cur_ = (cur_ + 1) % std::max(1, q.length);
        fire(cur_, q, velScale);
    }
    void playStep(int s, const Seq& q, float velScale)               // a note in Steps: that step
    {
        cur_ = std::max(0, std::min(kSteps - 1, s));
        transpose_ = 0.0f;
        fire(cur_, q, velScale);
    }
    void playNote(float semitones, float vel)                         // a note in Play: a hit at that pitch
    {
        transpose_ = semitones / 12.0f;
        hit(vel, 0.0f, 0.0f);
    }
    void setTranspose(float semitones) { transpose_ = semitones / 12.0f; }

    // ---- the effects' settings (once per process block of n samples; bpm: the tempo delays' tempo)
    void setupFx(const Settings& s, double bpm, int n)
    {
        for (int k = 0; k < 2; ++k)
        {
            fx_[k].setup(s.fxType[k], s.fxMix[k], s.fxP1[k], s.fxP2[k], bpm, 2 * n);
            fxOn_[k] = s.fxType[k] != anvfx::FxOff && s.fxMix[k] > 0.0f;
            fxPost_[k] = s.fxPost[k];
            postDry_[k] = fxOn_[k] && fxPost_[k] ? fx_[k].dryGain() : 1.0f;    // POST blends move the VCO to the effect
        }
        stereo_ = (fxOn_[0] && !fxPost_[0]) || (fxOn_[1] && !fxPost_[1]);   // a PRE effect: the filter and VCA twice
    }

    // ---- the sound
    void render(const Settings& s, const Seq& q, float* outL, float* outR, int n)
    {
        prepareBlock(s, q);
        for (int i = 0; i < n; ++i)
        {
            const double ppq = q.ppq + q.ppqPerSample * i;
            float l, r;
            voice(s, q, ppq, l, r);
            dec_.push(l);
            decR_.push(r);
            voice(s, q, ppq + 0.5 * q.ppqPerSample, l, r);
            dec_.push(l);
            decR_.push(r);
            outL[i] = outStage(dec_.out(), dcX_, dcY_);
            outR[i] = outStage(decR_.out(), dcXR_, dcYR_);
        }
    }

private:
    // the output stage: a DC block, then a soft knee from 0.7 to the full scale
    float outStage(float y, float& x1, float& y1) const
    {
        y1 = y - x1 + dcR_ * y1;
        x1 = y;
        y = y1;
        const float a = std::fabs(y);
        if (a > 0.7f) y = (y > 0 ? 1.0f : -1.0f) * (0.7f + 0.3f * sat((a - 0.7f) / 0.3f));
        return y;
    }

    // per block: what does not change from sample to sample
    void prepareBlock(const Settings& s, const Seq& q)
    {
        osc1_.setShape(s.shape1);
        osc2_.setShape(s.shape2);
        vcaEg_.setAttack(s.fast ? 0.001f : 0.1f, fs_);
        dcR_ = std::exp(-2.0f * kPi * 6.0f / sr_);
        patchedAdv_ = false;
        patched_ = 0;
        for (int c = 0; c < kCables; ++c)
            if (s.cableSrc[c] != SrcOff && s.cableDst[c] != DstOff)
            {
                patched_ |= 1u << s.cableDst[c];
                if (s.cableDst[c] == DstAdv) patchedAdv_ = true;
            }
        // the targets the knobs glide to (no zipper noise)
        tgt_[0] = s.f1Oct; tgt_[1] = s.f2Oct; tgt_[2] = s.lvl1; tgt_[3] = s.lvl2; tgt_[4] = s.noise;
        tgt_[5] = s.fm; tgt_[6] = s.cutoff; tgt_[7] = s.res; tgt_[8] = s.vcfMod; tgt_[9] = s.volume;
        tgt_[10] = s.env1; tgt_[11] = s.env2; tgt_[12] = s.vcfEnv;
        if (!smoothed_) { for (int k = 0; k < kSmooth; ++k) sm_[k] = tgt_[k]; smoothed_ = true; }
        smCoef_ = 1.0f - std::exp(-1.0f / (0.004f * fs_));
        decayVco_ = s.vcoDecay; decayVcf_ = s.vcfDecay; decayVca_ = s.vcaDecay;
        if (!(patched_ & (1u << DstOscDecay))) pitchEg_.setDecay(decayTime(decayVco_), fs_);
        if (!(patched_ & (1u << DstVcaDecay))) vcaEg_.setDecay(decayTime(decayVca_), fs_);
        if (!(patched_ & (1u << DstVcfDecay))) vcfEg_.setDecay(decayTime(decayVcf_) * vcfVelScale_, fs_);
        set_ = s;
        (void)q;
    }

    float rnd()
    {
        rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5;
        return (float)(int32_t)rng_ * (1.0f / 2147483648.0f);
    }

    // a step's pitch in octaves (its knob: -1..1)
    float stepOct(float knob, const Settings& s) const
    {
        float o = knob * s.rangeOct;
        if (s.quantize) o = std::round(o * 12.0f) / 12.0f;
        return o;
    }

    void fire(int st, const Seq& q, float velScale = 1.0f)
    {
        const Settings& s = set_;
        st = std::max(0, std::min(kSteps - 1, st));
        float v = q.vel[st];
        if (patched_ & (1u << DstVel)) v = std::max(0.0f, std::min(1.0f, dstV_[DstVel] / 5.0f));
        knobNow_ = q.pitch[st];
        hit(v * velScale, stepOct(q.pitch[st], s), q.pitch[st]);
    }

    void hit(float vel, float seqOct, float knob)
    {
        const Settings& s = set_;
        vel = std::max(0.0f, std::min(1.0f, vel));
        velNow_ = vel;
        knobNow_ = knob;
        seqOct_ = seqOct;
        // the velocity sets the envelopes' heights, and shortens the filter's decay (as the panel's VEL row does)
        vcfVelScale_ = 0.35f + 0.65f * vel;
        if (!(patched_ & (1u << DstVcfDecay))) vcfEg_.setDecay(decayTime(decayVcf_) * vcfVelScale_, fs_);
        pitchEg_.trigger(vel);
        vcfEg_.trigger(vel);
        vcaEg_.trigger(vel);
        trigLeft_ = trigLen_;
        if (s.vcoReset && vel > 0.0f) { resetOsc_ = true; }
    }

    // the patch bay's control voltages, from the last sample's outputs
    void patch(const Settings& s)
    {
        if (!patched_) return;
        float src[kNumSrc];
        src[SrcOff] = 0.0f;
        src[SrcOsc1] = 5.0f * last_[0];
        src[SrcOsc2] = 5.0f * last_[1];
        src[SrcOscEg] = 8.0f * pitchEg_.y;
        src[SrcTrig] = trigLeft_ > 0 ? 5.0f : 0.0f;
        src[SrcVel] = 5.0f * velNow_;
        src[SrcPitch] = 5.0f * knobNow_;
        src[SrcVcfEg] = 8.0f * vcfEg_.y;
        src[SrcVca] = 5.0f * last_[2];
        src[SrcVcaEg] = 8.0f * vcaEg_.y;
        for (float& v : dstV_) v = 0.0f;
        for (int c = 0; c < kCables; ++c)
            if (s.cableSrc[c] > SrcOff && s.cableSrc[c] < kNumSrc && s.cableDst[c] > DstOff && s.cableDst[c] < kNumDst)
                dstV_[s.cableDst[c]] += src[s.cableSrc[c]] * s.cableAmt[c];
    }
    bool rising(int d)
    {
        const float v = dstV_[d];
        bool& h = edgeHigh_[(size_t)d];
        if (!h && v > 2.5f) { h = true; return true; }
        if (h && v < 1.0f) h = false;
        return false;
    }

    void voice(const Settings& s, const Seq& q, double ppq, float& outL, float& outR)
    {
        for (int k = 0; k < kSmooth; ++k) sm_[k] += (tgt_[k] - sm_[k]) * smCoef_;
        patch(s);

        // ---- the clock: the patched ADV/CLOCK, the MPC's transport, or the TEMPO
        if (patched_)
        {
            if ((patched_ & (1u << DstPlay)) && rising(DstPlay))
            {
                running_ = !running_;
                if (running_ && q.clock == ClockInt && !patchedAdv_) { intPhase_ = 0.0; fire(cur_, q); }
            }
            if (patchedAdv_ && rising(DstAdv)) advance(q);
            if ((patched_ & (1u << DstTrig)) && rising(DstTrig)) fire(cur_, q);
        }
        if (!patchedAdv_ && running_)
        {
            if (q.clock == ClockInt)
            {
                float rate = q.bpm / 60.0f / (float)q.stepQuarters;
                if (patched_ & (1u << DstTempo)) rate *= std::exp2(std::max(-8.0f, std::min(8.0f, dstV_[DstTempo])));
                intPhase_ += rate / fs_;
                trigCap_ = (int)std::max(8.0f, 0.4f * fs_ / std::max(rate, 0.01f));
                if (intPhase_ >= 1.0) { intPhase_ -= std::floor(intPhase_); advance(q); }
            }
            else if (q.clock == ClockMpc && q.playing && q.ppqValid)
            {
                const double pos = ppq / q.stepQuarters;
                const long k = (long)std::floor(pos + 1e-9);
                if (!mpcActive_)
                {
                    mpcActive_ = true;
                    const double tol = 1.5 * 0.5 * q.ppqPerSample / q.stepQuarters;
                    lastK_ = (pos - (double)k) < tol ? k - 1 : k;
                }
                if (k != lastK_)
                {
                    lastK_ = k;
                    const int len = std::max(1, q.length);
                    cur_ = (int)(((k % len) + len) % len);
                    fire(cur_, q);
                }
            }
            else if (q.clock == ClockMpc) mpcActive_ = false;
        }
        if (q.clock != ClockInt) trigCap_ = trigLen_;

        // ---- the envelopes (a patched DECAY input moves its knob: 1 V a tenth of its turn)
        if (patched_ & (1u << DstOscDecay)) pitchEg_.setDecay(decayTime(decayVco_ + 0.1f * dstV_[DstOscDecay]), fs_);
        if (patched_ & (1u << DstVcfDecay)) vcfEg_.setDecay(decayTime(decayVcf_ + 0.1f * dstV_[DstVcfDecay]) * vcfVelScale_, fs_);
        if (patched_ & (1u << DstVcaDecay)) vcaEg_.setDecay(decayTime(decayVca_ + 0.1f * dstV_[DstVcaDecay]), fs_);
        const float peg = pitchEg_.tick(), feg = vcfEg_.tick(), aeg = vcaEg_.tick();
        if (trigLeft_ > 0) { --trigLeft_; if (trigLeft_ > trigCap_) trigLeft_ = trigCap_; }

        // ---- the oscillators (each drifts a little, a few cents, slowly: as analogue ones do)
        for (int d = 0; d < 2; ++d)
        {
            driftV_[d] += 2e-7f * rnd() - driftV_[d] * 2e-6f;
            drift_[d] = std::max(-0.004f, std::min(0.004f, drift_[d] * 0.9999995f + driftV_[d]));
        }
        const float seq1 = s.seqMod == SeqBoth ? seqOct_ : 0.0f;
        const float seq2 = s.seqMod != SeqOff ? seqOct_ : 0.0f;
        float o1 = sm_[0] + drift_[0] + depthOct(sm_[10], 6.0f) * peg + seq1 + transpose_;
        float o2 = sm_[1] + drift_[1] + depthOct(sm_[11], 6.0f) * peg + seq2 + transpose_;
        if (patched_ & (1u << DstOsc1Cv)) o1 += dstV_[DstOsc1Cv];
        if (patched_ & (1u << DstOsc2Cv)) o2 += dstV_[DstOsc2Cv];
        float fm = sm_[5];
        if (patched_ & (1u << DstFm)) fm += dstV_[DstFm] / 8.0f;
        fm = std::max(0.0f, std::min(1.5f, fm));
        o2 += 4.0f * fm * fm * last_[0];
        const float dt1 = std::min(0.45f, kBaseHz * std::exp2(std::max(-12.0f, std::min(8.0f, o1))) / fs_);
        const float dt2 = std::min(0.45f, kBaseHz * std::exp2(std::max(-12.0f, std::min(8.0f, o2))) / fs_);
        if (resetOsc_)
        {
            osc1_.restart(0.0f, dt1);
            osc2_.restart(0.0f, dt2);
            resetOsc_ = false;
        }
        bool wrapped = false;
        float ago = 0.0f;
        const float v1 = osc1_.tick(dt1, wrapped, ago);
        const float v2 = osc2_.tickSynced(dt2, s.sync && wrapped, ago);
        last_[0] = v1;
        last_[1] = v2;

        // ---- the noise (white, or pink by Paul Kellet's filter), or the patched EXT AUDIO in its place
        const float w = rnd();
        float nz = w;
        if (s.pink)
        {
            pink_[0] = 0.99886f * pink_[0] + w * 0.0555179f;
            pink_[1] = 0.99332f * pink_[1] + w * 0.0750759f;
            pink_[2] = 0.96900f * pink_[2] + w * 0.1538520f;
            pink_[3] = 0.86650f * pink_[3] + w * 0.3104856f;
            pink_[4] = 0.55000f * pink_[4] + w * 0.5329522f;
            pink_[5] = -0.7616f * pink_[5] - w * 0.0168980f;
            nz = (pink_[0] + pink_[1] + pink_[2] + pink_[3] + pink_[4] + pink_[5] + pink_[6] + w * 0.5362f) * 0.25f;
            pink_[6] = w * 0.115926f;
        }
        float noiseLvl = sm_[4];
        if (patched_ & (1u << DstNoiseLvl)) noiseLvl += dstV_[DstNoiseLvl] / 8.0f;
        noiseLvl = std::max(0.0f, std::min(1.2f, noiseLvl));
        const float noiseIn = (patched_ & (1u << DstExt)) ? dstV_[DstExt] / 5.0f : nz;

        // ---- the mixer: one source at the top of its LEVEL drives it a little, all three hard (a tanh, anti-aliased)
        auto taper = [](float x) { return 0.6f * x * std::sqrt(std::max(0.0f, x)); };
        // each VCO's PRE effect (stereo), between it and the mixer
        float v1L = v1, v1R = v1, v2L = v2, v2R = v2;
        if (fxOn_[0] && !fxPost_[0]) fx_[0].process(v1L, v1R);
        if (fxOn_[1] && !fxPost_[1]) fx_[1].process(v2L, v2R);
        const float t1 = taper(sm_[2]), t2 = taper(sm_[3]), nIn = taper(noiseLvl) * noiseIn;
        const float d1 = t1 * postDry_[0], d2 = t2 * postDry_[1];
        const float mix = drive_.tick(d1 * v1L + d2 * v2L + nIn);
        const float mixR = stereo_ ? driveR_.tick(d1 * v1R + d2 * v2R + nIn) : mix;

        // ---- the filter
        float fOct = depthOct(sm_[12], 7.0f) * feg;
        const float modSrc = (patched_ & (1u << DstVcfMod)) ? dstV_[DstVcfMod] : 2.5f * nz;
        fOct += 1.6f * sm_[8] * sm_[8] * modSrc;
        const float fc = std::max(12.0f, std::min(0.42f * fs_, cutoffHz(sm_[6]) * std::exp2(std::max(-14.0f, std::min(14.0f, fOct)))));
        const float g = std::tan(kPi * fc / fs_);
        const float k = 4.6f * std::pow(std::max(0.0f, sm_[7]), 1.5f);
        const float f = ladder_.tick(mix, g, k, s.hp);
        float fR = f;
        if (stereo_) fR = ladderR_.tick(mixR, g, k, s.hp);
        else { ladderR_ = ladder_; driveR_ = drive_; }       // one path: the right keeps the left's state, to part from it

        // ---- the VCA
        float gain = aeg;
        if (patched_ & (1u << DstVcaCv)) gain += dstV_[DstVcaCv] / 8.0f;
        gain = std::max(0.0f, std::min(1.5f, gain));
        float vcaL = f * gain, vcaR = fR * gain;
        last_[2] = 0.5f * (vcaL + vcaR);
        // each VCO's POST effect: a send of the VCO at its LEVEL through the VCA's gain, its return after the VCA
        for (int d = 0; d < 2; ++d)
        {
            if (!fxOn_[d] || !fxPost_[d]) continue;
            // (the effect gets the VCO as PRE does, at full scale, times the VCA's gain; LEVEL scales its return)
            const float x = (d == 0 ? v1 : v2) * gain, lvl = d == 0 ? t1 : t2;
            float l = x, r = x;
            fx_[d].processWet(l, r);
            vcaL += lvl * l;
            vcaR += lvl * r;
        }
        const float out = 2.4f * sm_[9] * sm_[9];
        outL = vcaL * out;
        outR = vcaR * out;
    }

    static constexpr int kSmooth = 13;
    float sr_ = 44100.0f, fs_ = 88200.0f;
    Osc osc1_, osc2_;
    Env pitchEg_, vcfEg_, vcaEg_;
    Ladder ladder_, ladderR_;
    DriveAdaa drive_, driveR_;
    HalfBand dec_, decR_;
    anvfx::FxSlot fx_[2];
    bool fxOn_[2] = {false, false}, fxPost_[2] = {true, true}, stereo_ = false;
    float postDry_[2] = {1.0f, 1.0f};
    std::array<float, 7> pink_{};
    float drift_[2] = {0, 0}, driftV_[2] = {0, 0};
    float last_[3] = {0, 0, 0};                  // VCO 1, VCO 2, the VCA: for the patch bay and FM
    float dstV_[kNumDst] = {};
    std::array<bool, kNumDst> edgeHigh_{};
    uint32_t patched_ = 0;
    bool patchedAdv_ = false;
    float tgt_[kSmooth] = {}, sm_[kSmooth] = {}, smCoef_ = 0.01f;
    bool smoothed_ = false;
    float decayVco_ = 0.3f, decayVcf_ = 0.4f, decayVca_ = 0.5f, vcfVelScale_ = 1.0f;
    float velNow_ = 0, knobNow_ = 0, seqOct_ = 0, transpose_ = 0;
    int trigLeft_ = 0, trigLen_ = 441, trigCap_ = 441;
    bool resetOsc_ = false;
    bool running_ = true;
    int cur_ = 0;
    double intPhase_ = 0.0;
    bool mpcActive_ = false;
    long lastK_ = 0;
    float dcX_ = 0, dcY_ = 0, dcXR_ = 0, dcYR_ = 0, dcR_ = 0.999f;
    uint32_t rng_ = 0x1234567u;
    Settings set_;                               // this block's settings (the sequencer's keys come between blocks)
};

}  // namespace anvil
