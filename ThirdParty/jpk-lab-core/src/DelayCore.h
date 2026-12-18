// Copyright (c) Johan Plus Kei, Kazufumi Nishida
#pragma once
// jpk-lab-core — DelayCore.h: a small learning delay (MSN080 Echo).
//   dual-mono feedback delay; Time is set in ms (the product turns a note value and the tempo into ms);
//   Low cut / High cut sit INSIDE the feedback loop, so every repeat is a little darker and thinner than the one before;
//   the output is dry + wet * Mix (Mix = send level: the first repeat has exactly the level Mix).
// Time changes cross-fade between two read points (no pitch glide). Pure C++ (no JUCE). Mix 0 passes the input unchanged (bit-exact), latency 0.
// analyse() runs the same code on an impulse and measures the repeats (time, count, level of each) and the band balance.
#include "RevCore.h"   // Biquad, Sums, WetMeter
#include <array>
#include <vector>
#include <cmath>
#include <algorithm>

namespace jpk::dly
{
enum class Note { N16 = 0, N8, N8D, N4, N4D, N2 };
constexpr int kNumNotes = 6;
inline double noteBeats (int n) { static const double b[kNumNotes] { 0.25, 0.5, 0.75, 1.0, 1.5, 2.0 }; return b[std::clamp (n, 0, kNumNotes - 1)]; }
inline const char* noteName (int n) { static const char* s[kNumNotes] { "1/16", "1/8", "1/8.", "1/4", "1/4.", "1/2" }; return s[std::clamp (n, 0, kNumNotes - 1)]; }
constexpr double kMaxMs = 3000.0, kMaxFb = 0.95, kLowOff = 20.5, kHighOff = 19990.0;

struct Params
{
    double timeMs = 500.0;
    double fb = 0.3;          // 0 … 0.95
    double lowHz = 20.0;      // in the loop: high-pass (<= kLowOff = off)
    double highHz = 20000.0;  // in the loop: low-pass (>= kHighOff = off)
    double mix = 0.0;         // 0 … 1
};

class Core
{
public:
    explicit Core (double sampleRate = 48000.0) : fs (sampleRate)
    {
        int n = 1; while (n < (int) (kMaxMs * 0.001 * fs) + 16) n <<= 1;
        for (auto& b : buf) b.assign ((size_t) n, 0.0f);
        mask = n - 1; setParams (Params {}, true);
    }
    void setParams (const Params& p, bool snap = false)
    {
        tgt = p; tgt.timeMs = std::clamp (tgt.timeMs, 1.0, kMaxMs); tgt.fb = std::clamp (tgt.fb, 0.0, kMaxFb); tgt.mix = std::clamp (tgt.mix, 0.0, 1.0);
        if (snap) { cur = tgt; curS = oldS = tgt.timeMs * 0.001 * fs; fade = 1.0; recompute(); }
        else if (std::abs (tgt.timeMs * 0.001 * fs - curS) > 0.5 && fade >= 1.0) { oldS = curS; curS = tgt.timeMs * 0.001 * fs; fade = 0.0; }
    }
    void reset() { for (auto& b : buf) std::fill (b.begin(), b.end(), 0.0f); w = 0; for (auto& q : hp) q.reset(); for (auto& q : lp) q.reset(); sleeping = false; }
    void processWet (const float* inL, const float* inR, float* wetL, float* wetR, int n)
    {
        int i = 0;
        while (i < n)
        {
            const int m = std::min (kStep, n - i); glide (m);
            for (int k = 0; k < m; ++k) { float yl, yr; tick (inL[i + k], inR[i + k], yl, yr); wetL[i + k] = (float) (cur.mix * yl); wetR[i + k] = (float) (cur.mix * yr); }
            i += m;
        }
    }
    /** In place: dry + wet * Mix. Mix 0 (settled) leaves the buffers untouched. */
    void process (float* l, float* r, int n)
    {
        if (cur.mix <= 0.0 && tgt.mix <= 0.0) { sleeping = true; return; }
        if (sleeping) { reset(); sleeping = false; }
        int i = 0;
        while (i < n)
        {
            const int m = std::min (kStep, n - i); glide (m);
            for (int k = 0; k < m; ++k) { float yl, yr; tick (l[i + k], r[i + k], yl, yr); l[i + k] += (float) (cur.mix * yl); r[i + k] += (float) (cur.mix * yr); }
            i += m;
        }
    }
private:
    static constexpr int kStep = 32;
    double fs; std::array<std::vector<float>, 2> buf; int mask = 0, w = 0;
    Params tgt, cur; double curS = 0, oldS = 0, fade = 1.0; bool sleeping = false;
    std::array<rev::detail::Biquad, 2> hp, lp; bool lowOn = false, highOn = false;

    void glide (int m)
    {
        const double a = 1.0 - std::exp (-(double) m / (0.030 * fs));
        auto go = [a] (double& c, double t) { c += (t - c) * a; if (std::abs (t - c) < 1.0e-7 * std::max (1.0, std::abs (t))) c = t; };
        go (cur.fb, tgt.fb); go (cur.mix, tgt.mix);
        { double lf = std::log (cur.lowHz), tf = std::log (tgt.lowHz); go (lf, tf); cur.lowHz = lf == tf ? tgt.lowHz : std::exp (lf); }
        { double lf = std::log (cur.highHz), tf = std::log (tgt.highHz); go (lf, tf); cur.highHz = lf == tf ? tgt.highHz : std::exp (lf); }
        if (fade < 1.0) { fade = std::min (1.0, fade + (double) m / (0.040 * fs)); if (fade >= 1.0) { oldS = curS; } }
        else if (std::abs (tgt.timeMs * 0.001 * fs - curS) > 0.5) { oldS = curS; curS = tgt.timeMs * 0.001 * fs; fade = 0.0; }
        recompute();
    }
    void recompute()
    {
        lowOn = cur.lowHz > kLowOff; highOn = cur.highHz < kHighOff;
        if (lowOn) for (auto& q : hp) q.setHigh (fs, cur.lowHz);
        if (highOn) for (auto& q : lp) q.setLow (fs, cur.highHz);
    }
    float read (int c, double d) const
    {
        d = std::clamp (d, 2.0, (double) mask - 4.0);
        const int i = (int) d; const float f = (float) (d - i); const auto& b = buf[(size_t) c];
        const float x0 = b[(size_t) ((w - i) & mask)], x1 = b[(size_t) ((w - 1 - i) & mask)];
        return x0 + (x1 - x0) * f;
    }
    void tick (float inL, float inR, float& outL, float& outR)
    {
        float y[2]; const float in[2] { inL, inR };
        for (int c = 0; c < 2; ++c)
        {
            double d = (double) read (c, curS);
            if (fade < 1.0) d = (double) read (c, oldS) * (1.0 - fade) + d * fade;
            if (highOn) d = lp[(size_t) c].run (d);
            if (lowOn) d = hp[(size_t) c].run (d);
            y[c] = (float) d;
        }
        for (int c = 0; c < 2; ++c) buf[(size_t) c][(size_t) w] = in[c] + (float) (cur.fb * y[c]);
        w = (w + 1) & mask;
        outL = y[0]; outR = y[1];
    }
};

//==============================================================================
struct Analysis
{
    static constexpr int kMaxEcho = 24;
    double firstMs = 0.0;     // ms: time of the first repeat (measured)
    int repeats = 0;          // number of repeats within 30 dB of the first
    double lowDb = 0.0;       // dB: change of the repeats' energy below 300 Hz against the same delay with both cuts off
    double highDb = 0.0;      // dB: change of the repeats' energy above 3 kHz against the same delay with both cuts off
    int shown = 0;            // how many of echoDb[] are valid
    std::array<float, kMaxEcho> echoDb {};   // level of each repeat re the first (dB), capped at 0 … -60
    double spanMs = 1000.0;   // time span for the picture
    std::vector<float> head;  // first kHead samples of the impulse response (left)
    static constexpr int kHead = 1 << 16;
};

inline Analysis analyse (const Params& pIn)
{
    constexpr double fs = 48000.0;
    Params p = pIn; p.mix = 1.0;
    const double fbEff = std::clamp (p.fb, 0.02, kMaxFb);
    const int expect = (int) std::ceil (std::log (0.0316) / std::log (fbEff)) + 2;
    const double secs = std::min (20.0, std::max (0.5, p.timeMs * 0.001 * (expect + 1)));
    const int n = (int) (secs * fs);
    Core c (fs); c.setParams (p, true);
    std::vector<float> in ((size_t) n, 0.0f), zl ((size_t) n), zr ((size_t) n); in[0] = 1.0f;
    c.processWet (in.data(), in.data(), zl.data(), zr.data(), n);
    Analysis a; a.firstMs = p.timeMs;
    const int T = std::max (1, (int) std::lround (p.timeMs * 0.001 * fs)), half = std::max (8, (int) (0.005 * fs));
    auto level = [&] (int k) { double e = 0; for (int i = std::max (0, k * T - half); i < std::min (n, k * T + half); ++i) e += (double) zl[(size_t) i] * zl[(size_t) i]; return e; };
    const double e1 = std::max (level (1), 1.0e-30);
    int count = 0;
    for (int k = 1; k * T - half < n; ++k)
    {
        const double db = 10.0 * std::log10 (std::max (level (k), 1.0e-30) / e1);
        if (k - 1 < Analysis::kMaxEcho) { a.echoDb[(size_t) (k - 1)] = (float) std::max (-60.0, std::min (0.0, db)); a.shown = k; }
        if (db >= -30.0) count = k; else break;
    }
    a.repeats = count;
    a.spanMs = std::max (400.0, p.timeMs * (std::min (count, Analysis::kMaxEcho) + 1.0));
    // band levels of the repeats: the change (dB) against the same delay with both cuts off (0 dB = not cut)
    auto bandE = [&] (const std::vector<float>& z, bool low, double f)
    {
        rev::detail::Biquad b0, b1; if (low) b0.setLow (fs, f); else b0.setHigh (fs, f); b1 = b0;
        double e = 0.0; for (int i = 0; i < n; ++i) { const double y = b1.run (b0.run ((double) z[(size_t) i])); e += y * y; }
        return std::max (e, 1.0e-30);
    };
    if (p.lowHz > kLowOff || p.highHz < kHighOff)
    {
        Params q = p; q.lowHz = 20.0; q.highHz = 20000.0;
        Core c2 (fs); c2.setParams (q, true);
        std::vector<float> yl ((size_t) n), yr ((size_t) n); c2.processWet (in.data(), in.data(), yl.data(), yr.data(), n);
        a.lowDb = 10.0 * std::log10 (bandE (zl, true, 300.0) / bandE (yl, true, 300.0));
        a.highDb = 10.0 * std::log10 (bandE (zl, false, 3000.0) / bandE (yl, false, 3000.0));
    }
    else { a.lowDb = 0.0; a.highDb = 0.0; }
    a.head.assign (zl.begin(), zl.begin() + std::min (n, Analysis::kHead)); a.head.resize ((size_t) Analysis::kHead, 0.0f);
    return a;
}
}
