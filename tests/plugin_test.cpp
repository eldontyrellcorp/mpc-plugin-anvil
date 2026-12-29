// SPDX-License-Identifier: GPL-3.0-only
// Copyright (C) 2026 Stephane Schmitz
//
// Anvil through the VST2 interface the MPC uses:
//   plugin_test build/native/anvil.so [--wav-dir DIR]   the checks (DIR: every program's two bars as WAVs)
//   plugin_test build/native/anvil.so --levels          prints src/program_levels.h (each program's VOLUME)
//   plugin_test build/native/anvil.so --report          each program's level, peak, pitch and decay
// every program under the MPC's transport (finite, sounds, no clipping, about as loud as the others), the
// sequencer's timing (MPC, INT, NOTES), the note modes, velocity, the patch bay, the filter, sync and FM,
// aliasing, the keys and the step light, programs and what the host is told, a project's state, 48 kHz, the cost.
#include "mpc_vst2_abi.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <complex>
#include <cstdio>
#include <cstring>
#include <dlfcn.h>
#include <string>
#include <vector>

typedef AEffect* (*Entry)(audioMasterCallback);
static Entry entry;
static int fails = 0;
static double hostRate = 44100;
static std::vector<int> automated;
static int displayUpdates = 0;
// the host's transport
static bool tPlaying = false;
static double tPpq = 0, tBpm = 120;

static VstIntPtr host(AEffect*, VstInt32 op, VstInt32 index, VstIntPtr, void*, float)
{
    static VstTimeInfo ti;
    if (op == audioMasterVersion) return 2400;
    if (op == audioMasterUpdateDisplay) displayUpdates++;
    if (op == audioMasterAutomate) automated.push_back(index);
    if (op == audioMasterGetTime)
    {
        std::memset(&ti, 0, sizeof ti);
        ti.sampleRate = hostRate;
        ti.tempo = tBpm;
        ti.ppqPos = tPpq;
        ti.flags = kVstTempoValid | kVstPpqPosValid | (tPlaying ? kVstTransportPlaying : 0);
        return (VstIntPtr)&ti;
    }
    return 0;
}
static void check(bool ok, const std::string& what)
{
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", what.c_str());
    if (!ok) fails++;
}
static std::string fmt(const char* f, double a, double b = 0, double c = 0)
{
    char s[256];
    std::snprintf(s, sizeof s, f, a, b, c);
    return s;
}

struct Note { double at; int status, d1, d2; };

struct Plug
{
    AEffect* e = nullptr;
    double rate;
    std::vector<float> right;                     // the right output of the last render
    explicit Plug(double r = 44100) : rate(r)
    {
        hostRate = r;
        e = entry(host);
        e->dispatcher(e, effOpen, 0, 0, nullptr, 0);
        e->dispatcher(e, effSetSampleRate, 0, 0, nullptr, (float)r);
        e->dispatcher(e, effSetBlockSize, 0, 256, nullptr, 0);
        e->dispatcher(e, effMainsChanged, 0, 1, nullptr, 0);
    }
    ~Plug()
    {
        e->dispatcher(e, effMainsChanged, 0, 0, nullptr, 0);
        e->dispatcher(e, effClose, 0, 0, nullptr, 0);
    }
    std::string name(int i) const { char b[128] = {0}; e->dispatcher(e, effGetParamName, i, 0, b, 0); return b; }
    std::string disp(int i) const { char b[128] = {0}; e->dispatcher(e, effGetParamDisplay, i, 0, b, 0); return b; }
    int find(const char* n) const
    {
        for (int i = 0; i < e->numParams; i++) if (name(i) == n) return i;
        std::printf("FAIL  no parameter %s\n", n);
        fails++;
        return 0;
    }
    float get(int i) const { return e->getParameter(e, i); }
    float get(const char* n) const { return get(find(n)); }
    void set(int i, float v) { e->setParameter(e, i, v); }
    void set(const char* n, float v) { set(find(n), v); }
    void pick(const char* n, int k, int of) { set(n, ((float)k + 0.5f) / (float)of); }
    void pct(const char* n, float p) { set(n, p / 100.0f); }               // a 0..100 % knob
    void bip(const char* n, float p) { set(n, (p + 100.0f) / 200.0f); }    // a -100..100 % knob
    void logv(const char* n, float v, float lo, float hi) { set(n, std::log(v / lo) / std::log(hi / lo)); }
    void oct(const char* n, float o) { set(n, (o + 5.0f) / 10.0f); }        // FREQUENCY in octaves from C3
    void program(int i) { e->dispatcher(e, effSetProgram, 0, i, nullptr, 0); }
    int programNow() const { return (int)e->dispatcher(e, effGetProgram, 0, 0, nullptr, 0); }
    std::string programName(int i) const { char b[64] = {0}; e->dispatcher(e, effGetProgramNameIndexed, i, 0, b, 0); return b; }
    int prog(const char* n) const
    {
        for (int i = 0; i < e->numPrograms; i++) if (programName(i) == n) return i;
        std::printf("FAIL  no program %s\n", n);
        fails++;
        return 0;
    }

    // seconds of sound (the left output), with the MIDI events at their times; the transport moves while playing
    std::vector<float> render(std::vector<Note> ev, double seconds, double* cost = nullptr)
    {
        std::sort(ev.begin(), ev.end(), [](const Note& a, const Note& b) { return a.at < b.at; });
        const size_t n = (size_t)(seconds * rate);
        std::vector<float> out(n);
        right.assign(n, 0.0f);
        float L[256], R[256];
        float* io[2] = {L, R};
        size_t k = 0;
        const auto t0 = std::chrono::steady_clock::now();
        for (size_t pos = 0; pos < n; pos += 256)
        {
            const size_t len = std::min<size_t>(256, n - pos);
            std::vector<VstMidiEvent> mes;
            // (an event at the very end, or after it, comes in the last block: a note-off is never lost)
            while (k < ev.size() && ((size_t)(ev[k].at * rate) < pos + len || pos + len >= n))
            {
                VstMidiEvent m;
                std::memset(&m, 0, sizeof m);
                m.type = kVstMidiType;
                m.byteSize = sizeof m;
                m.deltaFrames = (VstInt32)std::min<long>((long)len - 1, std::max<long>(0, (long)(ev[k].at * rate) - (long)pos));
                m.midiData[0] = (char)ev[k].status;
                m.midiData[1] = (char)ev[k].d1;
                m.midiData[2] = (char)ev[k].d2;
                mes.push_back(m);
                ++k;
            }
            if (!mes.empty())
            {
                std::vector<char> store(sizeof(VstEvents) + sizeof(VstEvent*) * mes.size());
                VstEvents* evs = reinterpret_cast<VstEvents*>(store.data());
                evs->numEvents = (VstInt32)mes.size();
                for (size_t i = 0; i < mes.size(); ++i) evs->events[i] = reinterpret_cast<VstEvent*>(&mes[i]);
                e->dispatcher(e, effProcessEvents, 0, 0, evs, 0);
            }
            std::memset(L, 0, sizeof L);
            std::memset(R, 0, sizeof R);
            e->processReplacing(e, io, io, (VstInt32)len);
            if (tPlaying) tPpq += tBpm / 60.0 * (double)len / rate;
            std::memcpy(&out[pos], L, sizeof(float) * len);
            std::memcpy(&right[pos], R, sizeof(float) * len);
        }
        if (cost) *cost = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() / seconds;
        return out;
    }
    std::vector<float> quiet(double seconds) { return render({}, seconds); }
};

// ------------------------------------------------------------------------------------------------- measures
static double peak(const std::vector<float>& x, size_t a = 0, size_t b = 0)
{
    if (b == 0 || b > x.size()) b = x.size();
    double p = 0;
    for (size_t i = a; i < b; ++i) p = std::max(p, (double)std::fabs(x[i]));
    return p;
}
static double rms(const std::vector<float>& x, size_t a = 0, size_t b = 0)
{
    if (b == 0 || b > x.size()) b = x.size();
    double s = 0;
    for (size_t i = a; i < b; ++i) s += (double)x[i] * x[i];
    return b > a ? std::sqrt(s / (double)(b - a)) : 0.0;
}
static double db(double v) { return 20.0 * std::log10(std::max(v, 1e-12)); }
static bool finite(const std::vector<float>& x)
{
    for (float v : x) if (!std::isfinite(v)) return false;
    return true;
}
// onsets: where a 3 ms frame's level jumps over three times the loudest of the 30 ms before it (times in seconds)
static std::vector<double> onsets(const std::vector<float>& x, double rate, double thresh = 0.01)
{
    std::vector<double> t;
    const size_t w = (size_t)(0.003 * rate);
    std::vector<double> lv;
    for (size_t i = 0; i + w <= x.size(); i += w) lv.push_back(rms(x, i, i + w));
    size_t last = 0;
    bool first = true;
    for (size_t f = 0; f < lv.size(); ++f)
    {
        double before = 0;
        for (size_t g = f >= 10 ? f - 10 : 0; g < f; ++g) before = std::max(before, lv[g]);
        if (lv[f] > thresh && lv[f] > 3.0 * before && (first || f - last > 10))
        {
            const size_t i = f * w;
            const double p = peak(x, i, i + 2 * w);
            size_t j = f > 0 ? i - w : i;
            while (j < i + 2 * w && std::fabs(x[j]) < 0.1 * p) ++j;
            t.push_back((double)j / rate);
            last = f;
            first = false;
        }
    }
    return t;
}
// the main frequency between a and b seconds (an FFT's highest bin, refined by its neighbours)
static double mainFreq(const std::vector<float>& x, double rate, double a, double b, double lo = 20, double hi = 8000)
{
    size_t i0 = (size_t)(a * rate), n = 1;
    while (n * 2 <= (size_t)((b - a) * rate)) n *= 2;
    std::vector<std::complex<double>> f(n);
    for (size_t i = 0; i < n; ++i)
    {
        const double w = 0.5 - 0.5 * std::cos(2 * M_PI * i / (n - 1));
        f[i] = i0 + i < x.size() ? x[i0 + i] * w : 0.0;
    }
    for (size_t j = 1, k = 0; j < n; ++j)
    {
        size_t bit = n >> 1;
        for (; k & bit; bit >>= 1) k ^= bit;
        k ^= bit;
        if (j < k) std::swap(f[j], f[k]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const std::complex<double> wl = std::polar(1.0, -2 * M_PI / (double)len);
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w = 1;
            for (size_t j = 0; j < len / 2; ++j)
            {
                const auto u = f[i + j], v = f[i + j + len / 2] * w;
                f[i + j] = u + v;
                f[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
    size_t best = 1;
    double bm = 0;
    for (size_t k = 1; k < n / 2 - 1; ++k)
    {
        const double fr = (double)k * rate / (double)n;
        if (fr < lo || fr > hi) continue;
        const double m = std::abs(f[k]);
        if (m > bm) { bm = m; best = k; }
    }
    const double a1 = std::abs(f[best - 1]), a2 = std::abs(f[best]), a3 = std::abs(f[best + 1]);
    const double d = 0.5 * (a1 - a3) / (a1 - 2 * a2 + a3);
    return ((double)best + d) * rate / (double)n;
}
// the spectrum's power (in dB) of the strongest bin that is not within 1 % of a harmonic of f0, against the
// strongest bin, over [a, b] seconds
static double inharmonic(const std::vector<float>& x, double rate, double a, double b, double f0)
{
    size_t i0 = (size_t)(a * rate), n = 1;
    while (n * 2 <= (size_t)((b - a) * rate)) n *= 2;
    std::vector<std::complex<double>> f(n);
    for (size_t i = 0; i < n; ++i)
    {
        // a Blackman-Harris window: its sidelobes stay under -92 dB
        const double t = 2 * M_PI * i / (n - 1);
        const double w = 0.35875 - 0.48829 * std::cos(t) + 0.14128 * std::cos(2 * t) - 0.01168 * std::cos(3 * t);
        f[i] = i0 + i < x.size() ? x[i0 + i] * w : 0.0;
    }
    for (size_t j = 1, k = 0; j < n; ++j)
    {
        size_t bit = n >> 1;
        for (; k & bit; bit >>= 1) k ^= bit;
        k ^= bit;
        if (j < k) std::swap(f[j], f[k]);
    }
    for (size_t len = 2; len <= n; len <<= 1)
    {
        const std::complex<double> wl = std::polar(1.0, -2 * M_PI / (double)len);
        for (size_t i = 0; i < n; i += len)
        {
            std::complex<double> w = 1;
            for (size_t j = 0; j < len / 2; ++j)
            {
                const auto u = f[i + j], v = f[i + j + len / 2] * w;
                f[i + j] = u + v;
                f[i + j + len / 2] = u - v;
                w *= wl;
            }
        }
    }
    double top = 0, worst = 0;
    for (size_t k = 2; k < n / 2; ++k)
    {
        const double fr = (double)k * rate / (double)n, m = std::abs(f[k]);
        top = std::max(top, m);
        const double h = fr / f0, near = std::fabs(h - std::round(h)) * f0;
        if (near > std::max(0.01 * fr, 6.0 * rate / (double)n) && fr > 30) worst = std::max(worst, m);
    }
    return db(worst / top);
}
// how long until the sound stays under -40 dB of its peak (seconds after a)
static double decayTo(const std::vector<float>& x, double rate, double a, double b, double belowDb = 40)
{
    const size_t i0 = (size_t)(a * rate), i1 = std::min(x.size(), (size_t)(b * rate));
    const double p = peak(x, i0, i1), th = p * std::pow(10.0, -belowDb / 20.0);
    size_t last = i0;
    for (size_t i = i0; i < i1; ++i) if (std::fabs(x[i]) > th) last = i;
    return (double)(last - i0) / rate;
}

static void writeWav(const std::string& path, const std::vector<float>& x, double rate)
{
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    const uint32_t n = (uint32_t)x.size(), bytes = n * 2, sr = (uint32_t)rate, br = sr * 2, sz = 36 + bytes;
    const uint16_t one = 1, bits = 16, align = 2;
    const uint32_t sixteen = 16;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&sz, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f);
    std::fwrite(&sixteen, 4, 1, f); std::fwrite(&one, 2, 1, f); std::fwrite(&one, 2, 1, f);
    std::fwrite(&sr, 4, 1, f); std::fwrite(&br, 4, 1, f); std::fwrite(&align, 2, 1, f); std::fwrite(&bits, 2, 1, f);
    std::fwrite("data", 1, 4, f); std::fwrite(&bytes, 4, 1, f);
    for (float v : x) { const int16_t s = (int16_t)std::max(-32767.0f, std::min(32767.0f, v * 32767.0f)); std::fwrite(&s, 2, 1, f); }
    std::fclose(f);
}

// two bars of a program at 120 BPM under the MPC's transport (from its first step)
static std::vector<float> bars(Plug& p, int prog, double seconds = 4.0, float volume = -1.0f)
{
    tPlaying = false;
    p.program(prog);
    if (volume >= 0) p.set(p.find("Volume"), volume);
    p.quiet(0.05);
    p.e->dispatcher(p.e, effMainsChanged, 0, 0, nullptr, 0);
    p.e->dispatcher(p.e, effMainsChanged, 0, 1, nullptr, 0);
    tPpq = 0;
    tPlaying = true;
    auto x = p.render({}, seconds);
    tPlaying = false;
    return x;
}

int main(int argc, char** argv)
{
    if (argc < 2) { std::fprintf(stderr, "usage: plugin_test anvil.so [--wav-dir DIR | --levels | --report]\n"); return 2; }
    void* h = dlopen(argv[1], RTLD_NOW);
    if (!h) { std::fprintf(stderr, "%s\n", dlerror()); return 2; }
    entry = (Entry)dlsym(h, "VSTPluginMain");
    if (!entry) entry = (Entry)dlsym(h, "main");
    const std::string mode = argc > 2 ? argv[2] : "";
    const std::string wavDir = (mode == "--wav-dir" && argc > 3) ? argv[3] : "";

    // ---------------------------------------------------------------- every program
    {
        Plug p;
        const int np = p.e->numPrograms;
        if (mode == "--levels" || mode == "--report")
        {
            // VOLUME for a two-bar RMS of -20 dBFS, the loudest moment kept under -3 dBFS
            std::vector<float> vols;
            for (int i = 0; i < np; ++i)
            {
                auto x = bars(p, i, 4.0, 0.7f);
                const double r = rms(x), pk = peak(x);
                if (mode == "--report")
                {
                    const auto on = onsets(x, p.rate);
                    std::printf("%-14s rms %6.1f dB  peak %6.1f dB  onsets %2d  f %7.1f Hz  decay %.2f s\n", p.programName(i).c_str(),
                                db(r), db(pk), (int)on.size(), on.empty() ? 0.0 : mainFreq(x, p.rate, on[0] + 0.01, on[0] + 0.12),
                                on.empty() ? 0.0 : decayTo(x, p.rate, on[0], on[0] + 2.0));
                    continue;
                }
                // the volume is squared in the output: a gain g needs sqrt(g) on the knob (then the soft knee)
                double g = std::pow(10.0, (-20.0 - db(r)) / 20.0);
                g = std::min(g, std::pow(10.0, (-3.0 - db(pk)) / 20.0));
                vols.push_back((float)std::max(20.0, std::min(100.0, 70.0 * std::sqrt(g))));
            }
            if (mode == "--levels")
            {
                std::printf("// generated by: build/tests/plugin_test build/native/anvil.so --levels  (each program's VOLUME; -1: the program's own)\n");
                std::printf("#pragma once\nstatic const float kProgramVolume[] = {");
                for (size_t i = 0; i < vols.size(); ++i) std::printf("%s%.1ff", i ? ", " : "", vols[i]);
                std::printf("};\n");
            }
            return 0;
        }
        double loudest = -200, softest = 200;
        std::string ln, sn;
        for (int i = 0; i < np; ++i)
        {
            const std::string nm = p.programName(i);
            auto x = bars(p, i);
            if (!wavDir.empty()) writeWav(wavDir + "/" + nm + ".wav", x, p.rate);
            const double r = db(rms(x)), pk = db(peak(x));
            check(finite(x) && r > -45 && pk < -0.3, fmt("program %.0f ", i) + nm + fmt(": %.1f dB RMS, %.1f dB peak", r, pk));
            if (r > loudest) { loudest = r; ln = nm; }
            if (r < softest) { softest = r; sn = nm; }
        }
        check(loudest - softest < 12.0, fmt("the programs within 12 dB of each other (%.1f dB): ", loudest - softest) + ln + " / " + sn);
    }

    // ---------------------------------------------------------------- the sequencer
    {
        Plug p;
        p.program(p.prog("INIT"));
        // INIT: every step at 70 %; the MPC at 120 BPM in 1/16: a step every 0.125 s from the transport's start
        tPpq = 0; tPlaying = true;
        auto x = p.render({}, 1.05);
        tPlaying = false;
        auto on = onsets(x, p.rate);
        bool even = on.size() == 9;
        for (size_t i = 0; i < on.size() && even; ++i) even = std::fabs(on[i] - 0.125 * (double)i) < 0.003;
        check(even, fmt("MPC clock: a step every 1/16 from the start (%.0f steps, the first at %.4f s)", (double)on.size(), on.empty() ? -1 : on[0]));
        // the step's light follows (told to the host)
        automated.clear();
        tPpq = 0.25 * 2 + 0.01; tPlaying = true;
        p.render({}, 0.1);
        tPlaying = false;
        p.quiet(0.05);
        const int stepView = p.find("Step");
        check(std::count(automated.begin(), automated.end(), stepView) > 0 && std::fabs(p.get(stepView) - 2.0f / 7.0f) < 0.01f,
              "the step's light: step 3 at 2/16 of a bar, the host told");
        // stopped transport: silence; PLAY/STOP off: silence with the transport running
        p.quiet(2.0);
        x = p.quiet(1.0);
        check(peak(x) < 1e-3, "transport stopped: no steps");
        p.set("Play/Stop", 0.0f);
        tPpq = 0; tPlaying = true;
        x = p.render({}, 1.0);
        tPlaying = false;
        check(peak(x) < 1e-3, "PLAY/STOP off: no steps with the transport running");
        p.set("Play/Stop", 1.0f);
        // SCALE 1/8: a step every 0.25 s
        p.pick("Scale", 1, 8);
        p.quiet(1.0);
        tPpq = 0; tPlaying = true;
        x = p.render({}, 1.05);
        tPlaying = false;
        on = onsets(x, p.rate);
        check(on.size() == 5 && std::fabs(on[4] - 1.0) < 0.003, fmt("SCALE 1/8: 5 steps in a second (%.0f)", (double)on.size()));
        // 1/8T: three to a beat
        p.pick("Scale", 5, 8);
        p.quiet(1.0);
        tPpq = 0; tPlaying = true;
        x = p.render({}, 0.99);
        tPlaying = false;
        on = onsets(x, p.rate);
        check(on.size() == 6 && std::fabs(on[3] - 0.5) < 0.003, fmt("SCALE 1/8T: 6 steps in a second (%.0f)", (double)on.size()));
        p.pick("Scale", 2, 8);
        // LENGTH 3: steps 1, 2, 3, 1, ... (the step's pitch shows it: step 1 an octave up)
        p.set("Pitch 1", (100.0f / 5.0f + 100.0f) / 200.0f);       // +1 octave on the 5-octave range
        p.pick("Length", 2, 8);
        p.quiet(1.0);
        tPpq = 0; tPlaying = true;
        x = p.render({}, 0.5);
        tPlaying = false;
        const double f1 = mainFreq(x, p.rate, 0.005, 0.12), f2 = mainFreq(x, p.rate, 0.13, 0.245), f4 = mainFreq(x, p.rate, 0.38, 0.495);
        check(std::fabs(f1 / f2 - 2.0) < 0.05 && std::fabs(f4 / f1 - 1.0) < 0.03, fmt("LENGTH 3: step 4 is step 1 again (%.1f, %.1f, %.1f Hz)", f1, f2, f4));
        p.pick("Length", 7, 8);
        p.set("Pitch 1", 0.5f);
        // INT at 120 BPM, 1/8: from PLAY/STOP, a step every 0.25 s
        p.pick("Clock", 0, 3);
        p.pick("Scale", 1, 8);
        p.logv("Tempo", 120, 10, 10000);
        p.set("Play/Stop", 0.0f);
        p.quiet(1.0);
        p.set("Play/Stop", 1.0f);
        x = p.render({}, 1.05);
        on = onsets(x, p.rate);
        check(on.size() == 5 && on[0] < 0.01 && std::fabs(on[4] - on[0] - 1.0) < 0.004,
              fmt("INT clock, 120 BPM, 1/8: 5 steps in a second from PLAY (%.0f, the first at %.4f s)", (double)on.size(), on.empty() ? -1 : on[0]));
        check(p.disp(p.find("Tempo")) == "120 BPM", "TEMPO shows " + p.disp(p.find("Tempo")));
        p.set("Play/Stop", 0.0f);
        // NOTES: each note the next step
        p.pick("Clock", 1, 3);
        p.set("Pitch 2", (100.0f / 5.0f + 100.0f) / 200.0f);
        p.quiet(2.0);
        const int sb = (int)std::lround(p.get(stepView) * 7);
        x = p.render({{0.1, 0x90, 40, 100}, {0.4, 0x90, 40, 100}, {0.7, 0x90, 40, 100}}, 1.0);
        on = onsets(x, p.rate);
        const int s0 = (int)std::lround(p.get(stepView) * 7);
        check(on.size() == 3 && std::fabs(on[0] - 0.1) < 0.004, fmt("NOTES: three notes, three steps (%.0f, the first at %.4f s)", (double)on.size(), on.empty() ? -1 : on[0]));
        check(s0 == (sb + 3) % 8, fmt("NOTES: the step moved on three (step %.0f to %.0f)", sb + 1, s0 + 1));
        p.set("Pitch 2", 0.5f);
        // Play: a note a hit at its pitch (C4: an octave over C3)
        p.pick("Clock", 2, 3);
        p.pick("Note Mode", 0, 2);
        p.set("VCO1 Envelope", 0.5f);
        p.set("Cutoff", 1.0f);
        p.quiet(1.0);
        x = p.render({{0.05, 0x90, 60, 100}, {0.5, 0x90, 72, 100}}, 0.9);
        const double c3 = mainFreq(x, p.rate, 0.08, 0.3), c4 = mainFreq(x, p.rate, 0.53, 0.75);
        check(std::fabs(c3 - 130.81) < 2.0 && std::fabs(c4 / c3 - 2.0) < 0.02, fmt("Note Mode Play: C3 %.2f Hz, C4 %.2f Hz", c3, c4));
        // velocity: a softer note is softer
        x = p.render({{0.05, 0x90, 60, 127}, {0.5, 0x90, 60, 40}}, 0.9);
        check(peak(x, (size_t)(0.5 * p.rate)) < 0.5 * peak(x, 0, (size_t)(0.4 * p.rate)), "a note's velocity scales the hit");
        // Steps: C1 + 2 plays step 3 (its pitch a fifth up, quantized on one octave)
        p.pick("Note Mode", 1, 2);
        p.pick("Pitch Range", 2, 3);
        p.pick("Quantize", 1, 2);
        p.set("Pitch 3", (700.0f / 12.0f + 100.0f) / 200.0f);
        check(p.disp(p.find("Pitch 3")) == "+7 st", "a quantized step shows semitones: " + p.disp(p.find("Pitch 3")));
        p.quiet(1.0);
        x = p.render({{0.05, 0x90, 38, 100}}, 0.4);
        const double fifth = mainFreq(x, p.rate, 0.08, 0.3);
        check(std::fabs(fifth / 130.81 - std::pow(2.0, 7.0 / 12.0)) < 0.01 && std::lround(p.get(stepView) * 7) == 2,
              fmt("Note Mode Steps: note 38 plays step 3, a fifth up (%.2f Hz)", fifth));
        // a step at velocity 0 is silent (the last hit goes on decaying)
        p.set("Vel 1", 0.0f);
        p.quiet(3.0);
        x = p.render({{0.05, 0x90, 36, 100}}, 0.4);
        check(peak(x) < 1e-3, "a step at velocity 0 does not sound");
        // TRIGGER and ADVANCE keys: they play, spring back, and tell the host
        p.set("Vel 1", 0.7f);
        p.quiet(3.0);
        automated.clear();
        p.set("Trigger", 1.0f);
        x = p.render({}, 0.3);
        const int trig = p.find("Trigger");
        check(peak(x) > 0.05 && p.get(trig) < 0.5f && std::count(automated.begin(), automated.end(), trig) > 0,
              "TRIGGER plays the step and springs back");
        const int before = (int)std::lround(p.get(stepView) * 7);
        p.set("Advance", 1.0f);
        x = p.render({}, 0.3);
        check(peak(x) > 0.05 && (int)std::lround(p.get(stepView) * 7) == (before + 1) % 8 && p.get(p.find("Advance")) < 0.5f,
              "ADVANCE moves on a step, plays it and springs back");
    }

    // ---------------------------------------------------------------- the voice
    {
        Plug p;
        p.program(p.prog("INIT"));
        p.pick("Clock", 1, 3);                  // NOTES: a note plays the next step
        for (int i = 0; i < 8; ++i) { p.set(("Vel " + std::to_string(i + 1)).c_str(), 1.0f); }
        // the filter: a resonance at the top rings at its cutoff (1 kHz) after a hit
        p.set("VCO1 Level", 0.0f);
        p.pct("Noise/Ext", 100);
        p.set("Cutoff", (float)(std::log(1000.0 / 20.0) / std::log(1000.0)));
        p.pct("Resonance", 100);
        p.pct("VCA Decay", 75);
        p.quiet(0.5);
        auto x = p.render({{0.0, 0x90, 60, 127}}, 0.6);
        const double ring = mainFreq(x, p.rate, 0.1, 0.5, 200, 4000);
        check(std::fabs(ring / 1000.0 - 1.0) < 0.12 && peak(x) < 0.99, fmt("resonance at the top: rings at %.0f Hz (cutoff 1 kHz)", ring));
        // HP lets the highs through and not the lows
        p.pct("Resonance", 0);
        p.pct("Noise/Ext", 0);
        p.pct("VCO1 Level", 90);
        p.oct("VCO1 Frequency", -2);           // 32.7 Hz
        p.pick("VCF Mode", 1, 2);
        p.quiet(0.5);
        x = p.render({{0.0, 0x90, 60, 127}}, 0.4);
        const double hpLow = rms(x, (size_t)(0.05 * p.rate), (size_t)(0.3 * p.rate));
        p.pick("VCF Mode", 0, 2);
        p.quiet(0.5);
        x = p.render({{0.0, 0x90, 60, 127}}, 0.4);
        const double lpLow = rms(x, (size_t)(0.05 * p.rate), (size_t)(0.3 * p.rate));
        check(hpLow < 0.3 * lpLow, fmt("HP at 1 kHz takes the 33 Hz triangle down (%.1f dB under LP)", db(lpLow / hpLow)));
        // the VCO envelope: the pitch falls from the hit (a kick)
        p.set("Cutoff", 1.0f);
        p.oct("VCO1 Frequency", -1.5f);
        p.bip("VCO1 Envelope", 60);
        p.pct("VCO EG Decay", 35);
        p.quiet(0.5);
        x = p.render({{0.0, 0x90, 60, 127}}, 0.5);
        const double early = mainFreq(x, p.rate, 0.0, 0.03, 30, 2000), late = mainFreq(x, p.rate, 0.25, 0.45, 20, 2000);
        check(early > 1.5 * late && std::fabs(late - 46.2) < 2.0, fmt("the VCO envelope: %.0f Hz at the hit, %.1f Hz later", early, late));
        p.bip("VCO1 Envelope", 0);
        // a square at 3.5 kHz: band-limited (nothing off its harmonics within 60 dB)
        p.pick("VCO1 Shape", 1, 2);
        p.oct("VCO1 Frequency", std::log2(3520.0 / 130.8128));
        p.pct("VCA Decay", 90);
        p.quiet(0.5);
        x = p.render({{0.0, 0x90, 60, 127}}, 0.7);
        const double al = inharmonic(x, p.rate, 0.2, 0.6, 3520.0);
        check(al < -60, fmt("a square at 3.5 kHz: aliasing at %.1f dB", al));
        // a triangle at 3.5 kHz as well
        p.pick("VCO1 Shape", 0, 2);
        p.quiet(0.5);
        x = p.render({{0.0, 0x90, 60, 127}}, 0.7);
        const double alt = inharmonic(x, p.rate, 0.2, 0.6, 3520.0);
        check(alt < -70, fmt("a triangle at 3.5 kHz: aliasing at %.1f dB", alt));
        // hard sync: VCO 2 (at 700 Hz) restarted by VCO 1 (220 Hz): its harmonics are VCO 1's, band-limited
        p.pct("VCO1 Level", 0);
        p.oct("VCO1 Frequency", std::log2(220.0 / 130.8128));
        p.oct("VCO2 Frequency", std::log2(700.0 / 130.8128));
        p.pct("VCO2 Level", 90);
        p.pick("Hard Sync", 1, 2);
        p.quiet(0.5);
        x = p.render({{0.0, 0x90, 60, 127}}, 0.7);
        const double sy = inharmonic(x, p.rate, 0.2, 0.6, 220.0);
        check(sy < -55, fmt("hard sync: VCO 2 on VCO 1's harmonics (others at %.1f dB)", sy));
        p.pick("Hard Sync", 0, 2);
        x = p.render({{0.0, 0x90, 60, 127}}, 0.7);
        check(inharmonic(x, p.rate, 0.2, 0.6, 220.0) > -30, "without sync VCO 2 is off VCO 1's harmonics");
        // 1-2 FM: sidebands appear
        p.pct("1-2 FM Amt", 40);
        p.quiet(0.5);
        x = p.render({{0.0, 0x90, 60, 127}}, 0.7);
        check(finite(x) && peak(x) < 0.99, "1-2 FM: finite, under the full scale");
        p.pct("1-2 FM Amt", 0);
        // VCA SLOW: a softer start
        p.pick("VCO2 Shape", 0, 2);
        p.pick("VCA Mode", 0, 2);
        p.quiet(0.5);
        x = p.render({{0.0, 0x90, 60, 127}}, 0.4);
        const double slow10 = peak(x, 0, (size_t)(0.01 * p.rate)), slowAll = peak(x);
        p.pick("VCA Mode", 1, 2);
        p.quiet(0.5);
        x = p.render({{0.0, 0x90, 60, 127}}, 0.4);
        const double fast10 = peak(x, 0, (size_t)(0.01 * p.rate));
        check(slow10 < 0.3 * slowAll && fast10 > 0.7 * peak(x), fmt("VCA FAST reaches its peak in 10 ms, SLOW does not (%.2f, %.2f)", fast10 / peak(x), slow10 / slowAll));
    }

    // ---------------------------------------------------------------- the patch bay
    {
        Plug p;
        p.program(p.prog("INIT"));
        p.pick("Clock", 2, 3);
        p.pick("Note Mode", 1, 2);
        // PITCH to VCA DECAY: a higher step decays longer
        p.pick("Cable 1 From", 6, 10);
        p.pick("Cable 1 To", 15, 16);
        p.set("Pitch 1", 0.1f);
        p.set("Pitch 2", 0.9f);
        p.set("Vel 1", 1.0f);
        p.set("Vel 2", 1.0f);
        p.pct("VCA Decay", 40);
        p.quiet(1.0);
        auto x = p.render({{0.0, 0x90, 36, 127}, {1.5, 0x90, 37, 127}}, 3.0);
        const double d1 = decayTo(x, p.rate, 0.0, 1.4), d2 = decayTo(x, p.rate, 1.5, 2.9);
        check(d2 > 2.0 * d1, fmt("PITCH to VCA DECAY: the higher step decays longer (%.2f s, %.2f s)", d1, d2));
        // OSC 1 (square at 8 Hz) to ADV/CLOCK: the sequencer runs on its own, eight steps a second
        p.pick("Cable 1 From", 1, 10);
        p.pick("Cable 1 To", 4, 16);
        p.pick("VCO1 Shape", 1, 2);
        p.oct("VCO1 Frequency", std::log2(8.0 / 130.8128));
        p.pct("VCO1 Level", 0);
        p.pct("Noise/Ext", 80);
        p.pct("VCA Decay", 20);
        for (int i = 0; i < 8; ++i) p.set(("Vel " + std::to_string(i + 1)).c_str(), 1.0f);
        for (int i = 0; i < 8; ++i) p.set(("Pitch " + std::to_string(i + 1)).c_str(), 0.5f);   // (a step's pitch moves the clock's VCO 1)
        p.pick("Clock", 1, 3);
        p.quiet(0.5);
        x = p.render({}, 2.0);
        const auto on = onsets(x, p.rate);
        check(on.size() >= 15 && on.size() <= 17, fmt("OSC 1 to ADV/CLOCK: %.0f steps in 2 s from an 8 Hz square", (double)on.size()));
        // all six cables at once: OSC 1 to OSC2 CV, VCA EG to VCF MOD, OSC EG to NOISE LEVEL, PITCH to VCF DECAY,
        // VCF EG to VCA CV (inverted), VELOCITY to 1-2 FM AMT
        const int cab[6][3] = {{1, 2, 20}, {9, 12, 100}, {3, 7, 60}, {6, 13, 100}, {7, 14, -50}, {5, 8, 100}};
        for (int c = 0; c < 6; ++c)
        {
            const std::string n = "Cable " + std::to_string(c + 1);
            p.pick((n + " From").c_str(), cab[c][0], 10);
            p.pick((n + " To").c_str(), cab[c][1], 16);
            p.bip((n + " Amount").c_str(), (float)cab[c][2]);
        }
        p.oct("VCO1 Frequency", -1.0f);
        p.pct("VCO1 Level", 80);
        p.pct("VCO2 Level", 80);
        p.pick("Clock", 0, 3);
        p.set("Play/Stop", 1.0f);
        x = p.render({}, 3.0);
        check(finite(x) && peak(x) < 1.0 && peak(x) > 0.01, fmt("six cables at once: finite, sounding, peak %.1f dB", db(peak(x))));
    }

    // ---------------------------------------------------------------- the effects (one per VCO, PRE or POST)
    {
        Plug p;
        auto hit = [&](double secs) { return p.render({{0.05, 0x90, 60, 110}, {0.1, 0x80, 60, 0}}, secs); };
        p.program(p.prog("SNARE"));
        p.pick("Note Mode", 0, 2);
        p.set("Play/Stop", 0.0f);
        p.quiet(0.1);
        auto x = hit(1.0);
        bool same = true;
        for (size_t i = 0; i < x.size(); ++i) same = same && x[i] == p.right[i];
        check(same && peak(x) > 0.05, "the effects off: both outputs the same (the sound as before)");
        // every type, PRE and POST, on both VCOs: finite and under the full scale
        int bad = 0;
        std::string worst;
        double worstPk = -200;
        for (int place = 0; place < 2; ++place)
            for (int t = 1; t < 39; ++t)
            {
                for (int k = 1; k <= 2; ++k)
                {
                    const std::string n = "VCO" + std::to_string(k) + " FX ";
                    p.pick((n + "Type").c_str(), t, 39);
                    p.pct((n + "Mix").c_str(), 80);
                    p.pct((n + "Param 1").c_str(), 70);
                    p.pct((n + "Param 2").c_str(), 70);
                    p.pick((n + "Place").c_str(), place, 2);
                }
                p.quiet(0.02);
                x = hit(0.8);
                const double pk = std::max(peak(x), peak(p.right));
                if (!finite(x) || !finite(p.right) || pk >= 1.0) { ++bad; worst += p.disp(p.find("VCO1 FX Type")) + (place ? " POST " : " PRE ") + fmt("%.2f; ", pk); }
                if (pk > worstPk) worstPk = pk;
                if (std::getenv("FXPEAKS") && pk > 0.7) std::printf("  %s %s %.2f\n", p.disp(p.find("VCO1 FX Type")).c_str(), place ? "POST" : "PRE", pk);
            }
        check(bad == 0, fmt("the 38 types, PRE and POST: finite, under the full scale (%.0f bad, the loudest %.1f dB) ", bad, db(worstPk)) + worst);
        // POST: a hall's tail rings on after the VCA's decay; PRE: the VCA cuts it
        for (int k = 1; k <= 2; ++k) p.pick(("VCO" + std::to_string(k) + " FX Type").c_str(), 0, 39);
        p.program(p.prog("RIMSHOT"));
        p.pick("Note Mode", 0, 2);
        p.set("Play/Stop", 0.0f);
        p.quiet(0.3);
        x = hit(1.5);
        const double dry = rms(x, (size_t)(0.6 * p.rate), (size_t)(1.0 * p.rate));
        p.pick("VCO1 FX Type", 7, 39);                                       // Hall
        p.pct("VCO1 FX Mix", 60);
        p.pct("VCO1 FX Param 1", 60);
        p.pick("VCO1 FX Place", 1, 2);
        p.quiet(0.02);
        check(p.disp(p.find("VCO1 FX Type")) == "Hall" && p.disp(p.find("VCO1 FX Param 1")).find(" s") != std::string::npos,
              "VCO1 FX: Hall, its decay in seconds: " + p.disp(p.find("VCO1 FX Param 1")));
        x = hit(1.5);
        const double post = rms(x, (size_t)(0.6 * p.rate), (size_t)(1.0 * p.rate));
        p.pick("VCO1 FX Place", 0, 2);
        p.quiet(1.5);
        x = hit(1.5);
        const double pre = rms(x, (size_t)(0.6 * p.rate), (size_t)(1.0 * p.rate));
        check(post > 20.0 * std::max(dry, pre), fmt("POST: the hall rings on after the hit (%.1f dB over the dry, %.1f dB over PRE)",
                                                    db(post / std::max(dry, 1e-9)), db(post / std::max(pre, 1e-9))));
        // PRE: a chorus makes the hit stereo, through the filter and the VCA
        p.program(p.prog("PLUCK BASS"));
        p.pick("Note Mode", 0, 2);
        p.set("Play/Stop", 0.0f);
        p.pick("VCO1 FX Type", 1, 39);                                       // Chorus
        p.pct("VCO1 FX Mix", 70);
        p.pick("VCO1 FX Place", 0, 2);
        p.quiet(0.1);
        x = hit(0.6);
        double diff = 0;
        for (size_t i = 0; i < x.size(); ++i) diff += (x[i] - p.right[i]) * (x[i] - p.right[i]);
        diff = std::sqrt(diff / (double)x.size());
        check(diff > 0.1 * rms(x) && finite(x), fmt("PRE chorus: the two outputs differ (%.1f dB under the left)", db(diff / rms(x))));
        // the cost with both slots on reverbs, PRE (the filter and VCA twice) at 48 kHz
        Plug q(48000);
        q.program(q.prog("ACID STEPS"));
        for (int k = 1; k <= 2; ++k)
        {
            const std::string n = "VCO" + std::to_string(k) + " FX ";
            q.pick((n + "Type").c_str(), 15, 39);                              // Rich Plate
            q.pct((n + "Mix").c_str(), 40);
            q.pick((n + "Place").c_str(), 0, 2);
        }
        q.pct("VCO2 Level", 60);
        double cost = 0;
        tPpq = 0; tPlaying = true;
        x = q.render({}, 4.0, &cost);
        tPlaying = false;
        check(finite(x) && cost < 0.08, fmt("two plates, PRE, at 48 kHz: %.2f %% of real time on this computer", cost * 100));
    }

    // ---------------------------------------------------------------- programs, the host, a project
    {
        Plug p;
        automated.clear();
        const int kick = p.prog("DEEP KICK");
        p.program(kick);
        p.quiet(0.05);
        const int pv = p.find("Program View");
        check(p.programNow() == kick && std::count(automated.begin(), automated.end(), p.find("Cutoff")) > 0 &&
                  std::fabs(p.get(pv) * (p.e->numPrograms - 1) - kick) < 0.5,
              "a program: its values told to the host, PROGRAM VIEW shows it");
        check(displayUpdates == 0, "never a display update");
        // a choice over a Q-Link's turn: equal zones
        p.set("Seq Pitch Mod", 0.5f);
        p.quiet(0.02);
        check(std::fabs(p.get("Seq Pitch Mod") - 0.5f) < 1e-4, "a three-way switch: the middle third is Off");
        p.set("Scale", 0.99f);
        p.quiet(0.02);
        check(std::fabs(p.get("Scale") - 1.0f) < 1e-4, "SCALE at the end of its turn: 1/32T");
        // a project's state: saved, changed, loaded; the host's echo of the program changes nothing
        p.pct("Cutoff", 33);
        void* chunk = nullptr;
        const VstIntPtr len = p.e->dispatcher(p.e, effGetChunk, 0, 0, &chunk, 0);
        std::vector<char> saved((char*)chunk, (char*)chunk + len);
        p.pct("Cutoff", 80);
        p.program(p.prog("SNARE"));
        p.e->dispatcher(p.e, effSetChunk, 0, (VstIntPtr)saved.size(), saved.data(), 0);
        p.program(kick);
        p.quiet(0.02);
        check(std::fabs(p.get("Cutoff") - 0.33f) < 0.005f && p.programNow() == kick, "a project's state comes back, the program's echo changes nothing");
    }

    // ---------------------------------------------------------------- 48 kHz, the cost
    {
        Plug p(48000);
        double cost = 0;
        auto x = bars(p, p.prog("ACID STEPS"));
        tPpq = 0; tPlaying = true;
        x = p.render({}, 4.0, &cost);
        tPlaying = false;
        const auto on = onsets(x, p.rate);
        check(finite(x) && on.size() >= 20, fmt("48 kHz: ACID STEPS plays (%.0f steps in 4 s)", (double)on.size()));
        check(cost < 0.05, fmt("the cost: %.2f %% of real time on this computer", cost * 100));
    }

    // ---------------------------------------------------------------- MIDI CC
    {
        Plug p;
        p.render({{0.0, 0xB0, 3, 127}, {0.0, 0xB0, 7, 0}}, 0.05);
        check(std::fabs(p.get(p.find("VCO1 Frequency")) - 1.0) < 0.01 && std::fabs(p.get(p.find("Volume"))) < 0.01,
              "CC 3 / CC 7 move VCO1 Frequency and Volume");
        p.render({{0.0, 0xB0, 3, 64}}, 0.05);
        check(std::fabs(p.get(p.find("VCO1 Frequency")) - 64.0 / 127.0) < 0.01, "CC 3 at 64 is half");
        p.render({{0.0, 0xB0, 2, 127}}, 0.05);
        check(std::fabs(p.get(p.find("Note Mode")) - 1.0) < 0.01, "CC 2 at 127 puts the switch Note Mode on its last position");
    }

    std::printf(fails ? "%d FAILED\n" : "ALL PASSED (0 failures)\n", fails);
    return fails ? 1 : 0;
}
