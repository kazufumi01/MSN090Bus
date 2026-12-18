// Copyright (c) Johan Plus Kei, Kazufumi Nishida
#pragma once
// jpk-lab-core — Saturation Core (for MSN050 Color): full-band saturator, two types.
//   Tape  symmetric tanh (odd harmonics).  Tube  asymmetric, bias follows the level (even harmonics, fatter when pushed).
// Shaper is y = S(g*x) / (g * slope0): the small-signal gain is 1, so Drive changes how much it distorts, not how loud quiet
// material is. First-order ADAA (antiderivative anti-aliasing). No oversampling in 0.1.14 (latency 0); aliasing is measured in tools/test_sat.
// DC from the Tube shaper is removed by subtracting a 5 Hz running mean of the added part (no filter on the signal itself).
// Drive below 0.01 dB (target and smoothed) skips the shaper: the output is the input bit for bit. Mix 0 is also the input.
#include <array>
#include <cmath>
#include <algorithm>
#include <vector>

namespace jpk::sat
{
enum class Type { Tape = 0, Tube = 1 };
constexpr double kSkipDb = 0.01;
constexpr double kPi = 3.14159265358979323846;

inline double logcosh (double x) { const double a = std::abs (x); return a + std::log1p (std::exp (-2.0 * a)) - 0.6931471805599453; }
inline double tubeBias (double env) { return 0.2 + 0.5 * std::min (1.0, env); }

/** The normalised shaper with unit small-signal gain, for the UI curve. x = input (full scale = 1), driveDb, bias (tube only). */
inline double curve (Type t, double x, double driveDb, double env = 0.5)
{
    const double g = std::pow (10.0, driveDb / 20.0), u = g * x;
    if (t == Type::Tape) return std::tanh (u) / g;
    const double b = tubeBias (env), th = std::tanh (b);
    return (std::tanh (u + b) - th) / (g * (1.0 - th * th));
}

class Core
{
public:
    explicit Core (double sampleRate = 48000.0) { prepare (sampleRate); }
    void prepare (double fs)
    {
        sr = fs; envCoef = 1.0 - std::exp (-1.0 / (fs * 0.08)); gCoef = 1.0 - std::exp (-1.0 / (fs * 0.03));
        dcK = 1.0 - std::exp (-2.0 * kPi * 5.0 / fs); reset();
    }
    void reset () { for (auto& s : st) s = {}; g = std::pow (10.0, driveDb / 20.0); }
    void set (Type t, double driveDbIn, double mixPct)
    {
        if (t != type) { type = t; for (auto& s : st) s.init = false; }
        driveDb = std::clamp (driveDbIn, 0.0, 36.0); mix = std::clamp (mixPct, 0.0, 100.0) * 0.01;
    }
    bool bypassed() const { return driveDb < kSkipDb && std::abs (g - 1.0) < 1e-4; }

    /** In place, stereo. */
    void process (float* L, float* R, int n)
    {
        const double gT = std::pow (10.0, driveDb / 20.0);
        float* io[2] = { L, R };
        for (int i = 0; i < n; ++i)
        {
            g += (gT - g) * gCoef;
            if (driveDb < kSkipDb && std::abs (g - 1.0) < 1e-4) { g = 1.0; for (auto& s : st) s.init = false; continue; }
            for (int c = 0; c < 2; ++c)
            {
                auto& s = st[(size_t) c];
                const double x = io[c][i], u = g * x;
                double b = 0.0, slope = 1.0;
                if (type == Type::Tube) { s.env += (std::abs (u) - s.env) * envCoef; b = tubeBias (s.env); const double th = std::tanh (b); slope = 1.0 - th * th; }
                if (! s.init) { s.u1 = u; s.init = true; }
                const double du = u - s.u1;
                double y;
                if (std::abs (du) < 1.0e-4) y = shape (0.5 * (u + s.u1), b);
                else y = (anti (u, b) - anti (s.u1, b)) / du;                  // the SAME bias for both terms (see dsp-notes)
                s.u1 = u;
                double wet = y / (g * slope);
                // DC (tube adds some): remove the slow mean of what was ADDED (wet - x), so the linear path keeps its phase and level
                s.dcy += (wet - x - s.dcy) * dcK; wet -= s.dcy;
                io[c][i] = (float) (x + mix * (wet - x));
            }
        }
    }

    /** Offline: drive a sine of f0 / levelDb through a fresh copy and read the first `n` harmonic levels in dB relative to H1
     *  (index 0 = H2). Used for the harmonic display and the even/odd reading. */
    static std::vector<double> harmonics (Type t, double driveDb, double mixPct, double fs, double f0 = 440.0, double levelDb = -12.0, int n = 7)
    {
        Core c (fs); c.set (t, driveDb, mixPct);
        const int warm = (int) (fs * 0.4), N = (int) (fs * 0.4);
        const double amp = std::pow (10.0, levelDb / 20.0);
        std::vector<float> a ((size_t) (warm + N)); for (int i = 0; i < warm + N; ++i) a[(size_t) i] = (float) (amp * std::sin (2.0 * kPi * f0 * i / fs));
        auto b = a; c.reset(); c.process (a.data(), b.data(), warm + N);
        std::vector<double> out; double h1 = 1e-30;
        for (int k = 1; k <= n + 1; ++k)
        {
            const double f = f0 * k; if (f > 0.45 * fs) { out.push_back (-120.0); continue; }
            double re = 0, im = 0, wsum = 0;
            for (int i = 0; i < N; ++i) { const double w = 0.5 - 0.5 * std::cos (2.0 * kPi * i / N); const double v = a[(size_t) (warm + i)] * w;
                re += v * std::cos (2.0 * kPi * f * (warm + i) / fs); im += v * std::sin (2.0 * kPi * f * (warm + i) / fs); wsum += w; }
            const double p = (re * re + im * im) / (wsum * wsum) * 4.0;
            if (k == 1) h1 = p; else out.push_back (10.0 * std::log10 (std::max (p, 1e-30) / h1));
        }
        return out;
    }
    /** Even minus odd harmonic level (dB, power sum of H2,H4,H6 against H3,H5,H7). Positive = even harmonics dominate. */
    static double evenMinusOdd (const std::vector<double>& h)
    {
        double e = 0, o = 0;
        for (size_t i = 0; i < h.size(); ++i) { const double p = std::pow (10.0, h[i] / 10.0); if (((i + 2) % 2) == 0) e += p; else o += p; }
        return 10.0 * std::log10 ((e + 1e-30) / (o + 1e-30));
    }

private:
    struct State { double u1 = 0, env = 0, dcy = 0; bool init = false; };
    double shape (double u, double b) const { return type == Type::Tape ? std::tanh (u) : std::tanh (u + b) - std::tanh (b); }
    double anti (double u, double b) const { return type == Type::Tape ? logcosh (u) : logcosh (u + b) - u * std::tanh (b); }

    double sr = 48000.0, envCoef = 0, gCoef = 0, dcK = 0.0007, driveDb = 0.0, mix = 1.0, g = 1.0;
    Type type = Type::Tape; std::array<State, 2> st {};
};

/** "Added distortion": what is in the output beyond a scaled copy of the input. Stream aligned input/output (no latency).
 *  a = <x,y>/<x,x> is the best linear gain; residual r = y - a x. Reading = 10 log10(<r,r> / <a x, a x>) (dB re linear part).
 *  Sums can be added over blocks (sliding window in the product). lowDiff = level change below `lowHz` (2-pole low-pass on both). */
struct Sums
{
    double xy = 0, xx = 0, yy = 0, lx = 0, ly = 0;
    Sums& operator+= (const Sums& o) { xy += o.xy; xx += o.xx; yy += o.yy; lx += o.lx; ly += o.ly; return *this; }
    Sums& operator-= (const Sums& o) { xy -= o.xy; xx -= o.xx; yy -= o.yy; lx -= o.lx; ly -= o.ly; return *this; }
    bool valid() const { return xx > 1e-9; }
    double addedDb() const { if (! valid()) return -120.0; const double a = xy / xx; const double r = yy - 2.0 * a * xy + a * a * xx; return 10.0 * std::log10 (std::max (r, 1e-30) / std::max (a * a * xx, 1e-30)); }
    double levelDiffDb() const { return ! valid() ? 0.0 : 10.0 * std::log10 (std::max (yy, 1e-30) / xx); }
    double lowDiffDb() const { return lx < 1e-9 ? 0.0 : 10.0 * std::log10 (std::max (ly, 1e-30) / lx); }
    /** Correlation between the output and the input (1 = same waveform). */
    double correlation() const { return (xx < 1e-9 || yy < 1e-9) ? 1.0 : xy / std::sqrt (xx * yy); }
};
class AddedMeter
{
public:
    explicit AddedMeter (double fs = 48000.0, double lowHz = 200.0) { const double w = std::tan (kPi * lowHz / fs), k = 1.0 + 1.41421356 * w + w * w;
        b0 = w * w / k; a1 = 2.0 * (w * w - 1.0) / k; a2 = (1.0 - 1.41421356 * w + w * w) / k; }
    void reset () { s = {}; lp[0] = {}; lp[1] = {}; }
    void push (float x, float y)
    {
        s.xy += (double) x * y; s.xx += (double) x * x; s.yy += (double) y * y;
        const double fx = lp[0].run (x, b0, a1, a2), fy = lp[1].run (y, b0, a1, a2); s.lx += fx * fx; s.ly += fy * fy;
    }
    /** The sums so far; starts a new block. */
    Sums take() { const Sums r = s; s = {}; return r; }
    double addedDb() const { return s.addedDb(); }
    double levelDiffDb() const { return s.levelDiffDb(); }
    double lowDiffDb() const { return s.lowDiffDb(); }
    double correlation() const { return s.correlation(); }
private:
    struct Lp { double z1 = 0, z2 = 0; double run (double x, double b0_, double a1_, double a2_) { const double y = b0_ * x + z1; z1 = 2.0 * b0_ * x - a1_ * y + z2; z2 = b0_ * x - a2_ * y; return y; } };
    double b0 = 0, a1 = 0, a2 = 0; Sums s; Lp lp[2];
};
}
