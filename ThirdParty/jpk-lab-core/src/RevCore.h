// Copyright (c) Johan Plus Kei, Kazufumi Nishida
#pragma once
// jpk-lab-core — RevCore.h: a small learning reverb (MSN070 Ambience).
//   pre-delay -> input diffusion (3 all-passes per side) -> 8-line feedback delay network (Hadamard, slowly modulated,
//   one-pole damping in the loop) -> Low cut / High cut on the wet signal -> added to the dry signal (Mix = send level).
// Pure C++ (no JUCE). The same code that runs in the plugin measures the reverb (analyse(): decay time, band balance, decay curve)
// so the numbers shown and judged are the ones you hear. Mix 0 passes the input unchanged (bit-exact); latency 0.
#include <array>
#include <vector>
#include <cmath>
#include <algorithm>
#include <cstdint>

namespace jpk::rev
{
enum class Type { Room = 0, Plate = 1, Hall = 2 };
constexpr double kPi = 3.14159265358979323846;
constexpr int kLines = 8;
constexpr double kMaxDecay = 8.0, kMaxPreMs = 200.0, kLowOff = 20.5, kHighOff = 19990.0;
constexpr double kNormDecay = 1.4;   // the decay time at which Mix 100 % gives a wet level equal to the dry level (for steady signals)

struct Params
{
    Type type = Type::Hall;
    double decay = 1.4;       // s, RT60 target (broadband)
    double preMs = 20.0;      // ms
    double lowHz = 20.0;      // wet high-pass (<= kLowOff = off)
    double highHz = 20000.0;  // wet low-pass (>= kHighOff = off)
    double mix = 0.0;         // 0 … 1 : the amount of wet added to the dry signal
};

namespace detail
{
inline bool isPrime (int n) { if (n < 2) return false; for (int d = 2; d * d <= n; ++d) if (n % d == 0) return false; return true; }
inline int nearestPrime (int n) { for (int k = 0;; ++k) { if (isPrime (n + k)) return n + k; if (n - k > 1 && isPrime (n - k)) return n - k; } }

struct TypeInfo { std::array<double, kLines> ms; std::array<double, 3> apMs; double apG, damp, modMs; };
inline const TypeInfo& info (Type t)
{
    static const TypeInfo room { { 11.3, 14.9, 17.3, 21.1, 24.7, 28.9, 32.3, 36.7 }, { 3.1, 5.3, 7.9 }, 0.55, 0.50, 0.15 };
    static const TypeInfo plate { { 19.3, 23.7, 28.1, 32.9, 37.3, 42.1, 47.9, 53.3 }, { 4.1, 6.7, 9.9 }, 0.70, 0.12, 0.40 };
    static const TypeInfo hall { { 33.7, 41.9, 49.3, 57.1, 64.7, 73.3, 82.9, 91.3 }, { 4.7, 8.1, 12.7 }, 0.60, 0.30, 0.45 };
    return t == Type::Room ? room : (t == Type::Plate ? plate : hall);
}

/** RBJ biquad (double, transposed direct form II). */
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void reset() { z1 = z2 = 0; }
    void setLow (double fs, double f, double q = 0.70710678)
    {
        const double w = 2.0 * kPi * std::min (f, 0.45 * fs) / fs, c = std::cos (w), a = std::sin (w) / (2.0 * q), n = 1.0 / (1.0 + a);
        b0 = (1.0 - c) * 0.5 * n; b1 = (1.0 - c) * n; b2 = b0; a1 = -2.0 * c * n; a2 = (1.0 - a) * n;
    }
    void setHigh (double fs, double f, double q = 0.70710678)
    {
        const double w = 2.0 * kPi * std::min (f, 0.45 * fs) / fs, c = std::cos (w), a = std::sin (w) / (2.0 * q), n = 1.0 / (1.0 + a);
        b0 = (1.0 + c) * 0.5 * n; b1 = -(1.0 + c) * n; b2 = b0; a1 = -2.0 * c * n; a2 = (1.0 - a) * n;
    }
    double run (double x) { const double y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; return y; }
};

struct Delay
{
    std::vector<float> buf; int mask = 0, w = 0;
    void alloc (int maxLen) { int n = 1; while (n < maxLen + 8) n <<= 1; buf.assign ((size_t) n, 0.0f); mask = n - 1; w = 0; }
    void clear() { std::fill (buf.begin(), buf.end(), 0.0f); w = 0; }
    void push (float x) { buf[(size_t) w] = x; w = (w + 1) & mask; }
    /** d >= 1 samples back from the newest (linear interpolation). */
    float read (double d) const
    {
        const int i = (int) d; const float f = (float) (d - i);
        const float a = buf[(size_t) ((w - 1 - i) & mask)], b = buf[(size_t) ((w - 2 - i) & mask)];
        return a + (b - a) * f;
    }
};
struct Allpass
{
    std::vector<float> buf; int len = 1, pos = 0; float g = 0.6f;
    void alloc (int n, float gain) { len = std::max (1, n); buf.assign ((size_t) len, 0.0f); pos = 0; g = gain; }
    void clear() { std::fill (buf.begin(), buf.end(), 0.0f); pos = 0; }
    float run (float x) { const float d = buf[(size_t) pos]; const float v = x - g * d; buf[(size_t) pos] = v; if (++pos >= len) pos = 0; return d + g * v; }
};
}

class Core
{
public:
    explicit Core (double sampleRate = 48000.0, double maxPreMs = kMaxPreMs) : fs (sampleRate), maxPre (maxPreMs) { build (Type::Hall); setParams (Params {}, true); }

    /** Set the target values. snap = jump there at once (analysis); otherwise the values glide (about 30 ms). */
    void setParams (const Params& p, bool snap = false)
    {
        if (p.type != type) { build (p.type); }
        tgt = p; tgt.decay = std::clamp (tgt.decay, 0.1, kMaxDecay); tgt.preMs = std::clamp (tgt.preMs, 0.0, maxPre);
        tgt.mix = std::clamp (tgt.mix, 0.0, 1.0);
        if (snap) { cur = tgt; recompute (true); }
    }
    void reset()
    {
        for (auto& d : lines) d.clear();
        for (auto& a : apL) a.clear();
        for (auto& a : apR) a.clear();
        pre[0].clear(); pre[1].clear(); lp.fill (0.0);
        for (auto& b : cutL) b.reset(); for (auto& b : cutR) b.reset(); for (auto& b : hcL) b.reset(); for (auto& b : hcR) b.reset();
        sleeping = false;
    }
    /** The wet signal alone (what Mix scales). */
    void processWet (const float* inL, const float* inR, float* wetL, float* wetR, int n)
    {
        int i = 0;
        while (i < n)
        {
            const int m = std::min (kStep, n - i);
            glide (m);
            const double wg = wetGain;
            for (int k = 0; k < m; ++k)
            {
                float yl = 0, yr = 0; tick (inL[i + k], inR[i + k], yl, yr);
                wetL[i + k] = (float) (wg * yl); wetR[i + k] = (float) (wg * yr);
            }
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
            const int m = std::min (kStep, n - i);
            glide (m);
            const double wg = wetGain;
            for (int k = 0; k < m; ++k)
            {
                float yl = 0, yr = 0; tick (l[i + k], r[i + k], yl, yr);
                l[i + k] += (float) (wg * yl); r[i + k] += (float) (wg * yr);
            }
            i += m;
        }
    }
    double sampleRate() const { return fs; }

private:
    static constexpr int kStep = 32;
    double fs; double maxPre;
    Type type = Type::Hall; Params tgt, cur;
    std::array<detail::Delay, kLines> lines; std::array<int, kLines> len {};
    std::array<detail::Allpass, 3> apL, apR; detail::Delay pre[2];
    std::array<double, kLines> gain {}, lp {}; std::array<double, kLines> phase {}, rate {};
    std::array<detail::Biquad, 2> cutL, cutR; bool lowOn = false, highOn = false;
    double dampA = 0.3, modDepth = 0.0, preSamples = 0.0, wetGain = 0.0, outScale = 1.0;
    bool sleeping = false;

    void build (Type t)
    {
        type = t; const auto& ti = detail::info (t); const double k = fs / 1000.0;
        for (int i = 0; i < kLines; ++i)
        {
            len[(size_t) i] = detail::nearestPrime ((int) std::lround (ti.ms[(size_t) i] * k));
            lines[(size_t) i].alloc (len[(size_t) i] + (int) (k * 3.0) + 16);
            rate[(size_t) i] = 0.11 + 0.037 * i; phase[(size_t) i] = 0.37 * i;   // Hz, start phase: fixed, so the sound is repeatable
        }
        for (int j = 0; j < 3; ++j)
        {
            apL[(size_t) j].alloc ((int) std::lround (ti.apMs[(size_t) j] * k), (float) ti.apG);
            apR[(size_t) j].alloc (detail::nearestPrime ((int) std::lround (ti.apMs[(size_t) j] * k * 1.13)), (float) ti.apG);
        }
        const int preLen = (int) std::ceil (maxPre * k) + 4; pre[0].alloc (preLen); pre[1].alloc (preLen);
        outScale = t == Type::Room ? 2.42 : (t == Type::Plate ? 2.06 : 3.2);
        dampA = std::pow (ti.damp, 48000.0 / fs); modDepth = ti.modMs * k;
        lp.fill (0.0);
    }
    /** One step of smoothing toward the targets. */
    void glide (int m)
    {
        const double a = 1.0 - std::exp (-(double) m / (0.030 * fs));
        auto go = [a] (double& c, double t) { c += (t - c) * a; if (std::abs (t - c) < 1.0e-7 * std::max (1.0, std::abs (t))) c = t; };
        go (cur.decay, tgt.decay); go (cur.preMs, tgt.preMs); go (cur.mix, tgt.mix);
        { double lf = std::log (cur.lowHz), tf = std::log (tgt.lowHz); go (lf, tf); cur.lowHz = lf == tf ? tgt.lowHz : std::exp (lf); }
        { double lf = std::log (cur.highHz), tf = std::log (tgt.highHz); go (lf, tf); cur.highHz = lf == tf ? tgt.highHz : std::exp (lf); }
        recompute (true);
    }
    void recompute (bool all)
    {
        if (! all) return;
        const double D = std::max (0.1, cur.decay);
        for (int i = 0; i < kLines; ++i) gain[(size_t) i] = std::pow (10.0, -3.0 * (double) len[(size_t) i] / (fs * D * 1.17));
        preSamples = std::max (1.0, cur.preMs * 0.001 * fs);
        wetGain = cur.mix * std::sqrt (kNormDecay / D) * outScale;
        lowOn = cur.lowHz > kLowOff; highOn = cur.highHz < kHighOff;
        if (lowOn) { for (auto* q : { &cutL[0], &cutL[1], &cutR[0], &cutR[1] }) q->setHigh (fs, cur.lowHz); }
        if (highOn) { for (auto* q : { &hcL[0], &hcL[1], &hcR[0], &hcR[1] }) q->setLow (fs, cur.highHz); }
    }
    std::array<detail::Biquad, 2> hcL, hcR;

    void tick (float inL, float inR, float& outL, float& outR)
    {
        // pre-delay
        pre[0].push (inL); pre[1].push (inR);
        float xl = pre[0].read (preSamples), xr = pre[1].read (preSamples);
        // input diffusion
        for (auto& a : apL) xl = a.run (xl);
        for (auto& a : apR) xr = a.run (xr);
        // read the lines (modulated), damp, decay
        double v[kLines];
        for (int i = 0; i < kLines; ++i)
        {
            auto& ph = phase[(size_t) i]; ph += rate[(size_t) i] / fs; if (ph >= 1.0) ph -= 1.0;
            const double d = (double) len[(size_t) i] + modDepth * std::sin (2.0 * kPi * ph) * (0.5 + 0.5 * (double) (i & 1));
            const double y = (double) lines[(size_t) i].read (std::max (1.0, d));
            lp[(size_t) i] = (1.0 - dampA) * y + dampA * lp[(size_t) i];
            v[i] = lp[(size_t) i] * gain[(size_t) i];
        }
        // taps (two orthogonal Hadamard rows: left / right are different mixtures)
        static const int sl[kLines] { 1, -1, 1, -1, 1, -1, 1, -1 }, sr[kLines] { 1, 1, -1, -1, 1, 1, -1, -1 };
        double wl = 0, wr = 0;
        for (int i = 0; i < kLines; ++i) { wl += sl[i] * v[i]; wr += sr[i] * v[i]; }
        // Hadamard feedback (orthogonal: no gain of its own)
        double h[kLines]; for (int i = 0; i < kLines; ++i) h[i] = v[i];
        for (int s = 1; s < kLines; s <<= 1)
            for (int i = 0; i < kLines; i += s << 1)
                for (int j = i; j < i + s; ++j) { const double a = h[j], b = h[j + s]; h[j] = a + b; h[j + s] = a - b; }
        const double nrm = 0.35355339059327373;   // 1/sqrt(8)
        for (int i = 0; i < kLines; ++i)
        {
            const double in = (i & 1) ? (double) xr : (double) xl;
            lines[(size_t) i].push ((float) (h[i] * nrm + in * 0.5));
        }
        double ol = wl * nrm, orr = wr * nrm;
        if (lowOn) { ol = cutL[1].run (cutL[0].run (ol)); orr = cutR[1].run (cutR[0].run (orr)); }
        if (highOn) { ol = hcL[1].run (hcL[0].run (ol)); orr = hcR[1].run (hcR[0].run (orr)); }
        outL = (float) ol; outR = (float) orr;
    }
};

//==============================================================================
/** What the reverb does, measured on its own impulse response (the same code as the plugin, 48 kHz, mono impulse into both sides). */
struct Analysis
{
    static constexpr int kEnv = 120, kHead = 1 << 16;
    double rt60 = 0.0;        // s, from the energy decay curve (T20 x 3)
    double preMs = 0.0;       // ms, the gap between the dry sound and the first reverb energy that is set by Pre-delay
    double lowDb = -120.0;    // dB: wet energy below 200 Hz re the whole wet energy
    double highDb = -120.0;   // dB: wet energy above 6 kHz re the whole wet energy
    double envSeconds = 1.0;  // the time span of env[]
    std::array<float, kEnv> env {};   // wet level (dB re the peak, window energy), 0 … -90
    std::vector<float> head;  // first kHead samples of the impulse response (left), for a spectrum
};

inline Analysis analyse (const Params& pIn)
{
    constexpr double fs = 48000.0;
    Params p = pIn; p.mix = 1.0;
    Core c (fs); c.setParams (p, true);
    const int n = (int) (fs * std::min (12.0, p.preMs * 0.001 + p.decay * 1.25 + 0.6));
    std::vector<float> in ((size_t) n, 0.0f), zl ((size_t) n), zr ((size_t) n);
    in[0] = 1.0f;
    c.processWet (in.data(), in.data(), zl.data(), zr.data(), n);
    Analysis a; a.preMs = p.preMs;
    // energy decay curve (Schroeder), T20 x 3
    std::vector<double> edc ((size_t) n + 1, 0.0);
    for (int i = n - 1; i >= 0; --i) edc[(size_t) i] = edc[(size_t) i + 1] + (double) zl[(size_t) i] * zl[(size_t) i];
    const double tot = std::max (edc[0], 1.0e-30);
    auto cross = [&] (double db) { const double lim = tot * std::pow (10.0, db / 10.0); for (int i = 0; i < n; ++i) if (edc[(size_t) i] <= lim) return (double) i / fs; return -1.0; };
    const double t5 = cross (-5.0), t25 = cross (-25.0);
    a.rt60 = (t5 >= 0.0 && t25 > t5) ? 3.0 * (t25 - t5) : p.decay;
    // band balance
    auto band = [&] (bool low, double f)
    {
        detail::Biquad b0, b1; if (low) { b0.setLow (fs, f); } else { b0.setHigh (fs, f); } b1 = b0;
        double e = 0.0; for (int i = 0; i < n; ++i) { const double y = b1.run (b0.run ((double) zl[(size_t) i])); e += y * y; }
        return 10.0 * std::log10 (std::max (e, 1.0e-30) / tot);
    };
    a.lowDb = band (true, 200.0); a.highDb = band (false, 6000.0);
    // decay curve for the picture
    a.envSeconds = std::max (0.3, p.preMs * 0.001 + a.rt60 * 1.1);
    const int win = std::max (1, (int) (a.envSeconds * fs / Analysis::kEnv));
    double peak = 1.0e-30; std::array<double, Analysis::kEnv> e {};
    for (int k = 0; k < Analysis::kEnv; ++k) { double s = 0; for (int i = k * win; i < std::min (n, (k + 1) * win); ++i) s += (double) zl[(size_t) i] * zl[(size_t) i]; e[(size_t) k] = s; peak = std::max (peak, s); }
    for (int k = 0; k < Analysis::kEnv; ++k) a.env[(size_t) k] = (float) std::max (-90.0, 10.0 * std::log10 (std::max (e[(size_t) k], 1.0e-30) / peak));
    a.head.assign (zl.begin(), zl.begin() + std::min (n, (int) Analysis::kHead)); a.head.resize ((size_t) Analysis::kHead, 0.0f);
    return a;
}

//==============================================================================
/** Wet-to-dry meter: stream aligned input x and output y (y = x + wet). Sums add over blocks (sliding window in the product). */
struct Sums
{
    double dd = 0, ww = 0;
    Sums& operator+= (const Sums& o) { dd += o.dd; ww += o.ww; return *this; }
    Sums& operator-= (const Sums& o) { dd -= o.dd; ww -= o.ww; return *this; }
    bool valid() const { return dd > 1e-9; }
    /** Reverb level re the dry signal (dB). */
    double wetDryDb() const { return ! valid() ? -120.0 : 10.0 * std::log10 (std::max (ww, 1e-30) / dd); }
};
class WetMeter
{
public:
    void reset() { s = {}; }
    void push (float x, float y) { const double w = (double) y - (double) x; s.dd += (double) x * x; s.ww += w * w; }
    Sums take() { const Sums r = s; s = {}; return r; }
private:
    Sums s;
};
}
