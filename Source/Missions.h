// Copyright (c) Johan Plus Kei, Kazufumi Nishida
#pragma once
#include "LabMission.h"
#include <array>
#include <vector>

// MSN090 Bus: 4 missions (Study Note basic 10 "Bus processing"). The compressor missions 9-1 / 9-2 reuse the values calibrated in MSN040 (2-1 / 2-2);
// the EQ missions 9-3 / 9-4 are scored on the exact EQ response (jpk::eq::responseDb), so they have no material dependence.
// Tolerances are the "advanced" ones; jpk::lab::toleranceScale() widens them for intermediate (x1.6) and beginner (x2.5).
namespace bm
{
using jpk::lab::Text;

enum class Metric { GRpk, HeadThrough, Recovery, EqLow, EqMid, EqHigh };

struct Goal { Metric m; Text name; const char* unit; float ref, tol; int decimals; };

struct Mission
{
    const char* code;
    Text title, task;
    // start / locked values
    float thr, ratio, knee, attack, release, makeup;
    float eqLow, eqMid, eqHigh;
    // which tools you may move (false = locked at the value above)
    bool freeThr, freeRatio, freeKnee, freeAttack, freeRelease, freeMakeup, freeLow, freeMid, freeHigh;
    bool drumsOnly;       // kick + hats/snare stem only (the kick hits are the beat grid for head-through / recovery); otherwise the full demo mix
    bool needsBypass;     // you must have listened to the Bypass at least once
    std::vector<Goal> goals;
    std::array<Text, 3> hints;
};

inline const std::array<Mission, 4>& missions()
{
    using M = Metric;
    static const std::array<Mission, 4> t { {
        { "9-1", { "ドラムバス：Threshold で1〜3 dB", "Drum bus: 1 to 3 dB with Threshold" },
          { "Ratio 4・Attack 30・Release 100 で固定。Threshold だけで、GR が約2 dB（1〜3 dB）になるようにする。", "Ratio 4, Attack 30, Release 100 are fixed. Use Threshold alone so the GR is about 2 dB (1 to 3 dB)." },
          0.0f, 4.0f, 6.0f, 30.0f, 100.0f, 0.0f,  0.0f, 0.0f, 0.0f,  true, false, false, false, false, false, false, false, false,  true, false,
          { { M::GRpk, { "GR（ピーク）", "GR (peak)" }, "dB", 2.0f, 0.4f, 1 } },
          { { { "バスのコンプは「かかっているのが分かるか分からないか」の量。", "Bus compression should be just noticeable." },
              { "GR が2 dB前後で止まる Threshold を探す。", "Find a Threshold where GR stays around 2 dB." },
              { "−21 dB 付近から始める。", "Start around −21 dB." } } } },
        { "9-2", { "ドラムバス：Attack / Release をテンポに合わせる", "Drum bus: Attack / Release to the tempo" },
          { "Threshold −21 で固定。Attack と Release を動かして、頭を潰さず、次の拍までに戻し、GR は1〜3 dBに保つ。", "Threshold −21 is fixed. Move Attack and Release so the head passes, it recovers by the next hit, and the GR stays at 1 to 3 dB." },
          -21.0f, 4.0f, 6.0f, 5.0f, 400.0f, 0.0f,  0.0f, 0.0f, 0.0f,  false, false, false, true, true, false, false, false, false,  true, false,
          { { M::HeadThrough, { "頭の通り（小さいほど通る）", "Head through (lower = more)" }, "", 0.25f, 0.25f, 2 }, { M::Recovery, { "次の拍での戻り残り", "Gain reduction left at the next hit" }, "dB", 0.25f, 0.25f, 2 }, { M::GRpk, { "GR（ピーク）", "GR (peak)" }, "dB", 2.0f, 1.0f, 1 } },
          { { { "テンポが速いほど、Release は短くします。", "The faster the tempo, the shorter the Release." },
              { "Attack を伸ばすと頭が残り、縮むとパンチが減ります。", "A longer Attack keeps the head; a shorter one loses punch." },
              { "拍の間隔（60000÷BPM ms）の半分以下を Release の目安に。", "Keep Release under half of the beat length (60000 ÷ BPM ms)." } } } },
        { "9-3", { "楽器バスEQ：300 Hz を少し引く", "Instrument bus EQ: a little less at 300 Hz" },
          { "コンプは外して、MID（300 Hz・Q 0.8）だけで約 −1.5 dB（−1〜−2 dB）引く。Bypass と聴き比べる。", "The compressor is out. Use MID (300 Hz, Q 0.8) alone to cut about 1.5 dB (1 to 2 dB), and compare with Bypass." },
          0.0f, 1.0f, 6.0f, 10.0f, 150.0f, 0.0f,  0.0f, 0.0f, 0.0f,  false, false, false, false, false, false, false, true, false,  false, true,
          { { M::EqMid, { "300 Hz の変化", "Change at 300 Hz" }, "dB", -1.5f, 0.4f, 1 } },
          { { { "バスのEQは「こもりを少し取る」程度。±1〜2 dBが目安。", "Bus EQ is a small touch: 1 to 2 dB either way." },
              { "MID を下げながら、こもりが減る所と、痩せ始める所の間を探す。", "Lower MID and find the point between less mud and thin." },
              { "−1.5 dB から始めて、Bypass と比べる。", "Start at −1.5 dB and compare with Bypass." } } } },
        { "9-4", { "ドラムバスEQ：8 kHz を少し持ち上げる", "Drum bus EQ: a little more at 8 kHz" },
          { "コンプは外して、HIGH（8 kHz シェルフ）で約 +1.5 dB 上げる。LOW（80 Hz）は動かさない。Bypass と聴き比べる。", "The compressor is out. Use HIGH (8 kHz shelf) to add about 1.5 dB and leave LOW (80 Hz) alone. Compare with Bypass." },
          0.0f, 1.0f, 6.0f, 10.0f, 150.0f, 0.0f,  0.0f, 0.0f, 0.0f,  false, false, false, false, false, false, true, false, true,  true, true,
          { { M::EqHigh, { "高域（シェルフより上）の変化", "Change in the highs (above the shelf)" }, "dB", 1.5f, 0.4f, 1 }, { M::EqLow, { "低域（シェルフより下）の変化・動かさない", "Change in the lows (leave it)" }, "dB", 0.0f, 0.8f, 1 } },
          { { { "ハイシェルフは上の帯域をまとめて持ち上げます。1〜2 dBで空気感が変わります。", "A high shelf lifts everything above it; 1 to 2 dB changes the air." },
              { "HIGH を少しずつ上げて、ハットの粒が見えてくる所で止める。", "Raise HIGH a little at a time and stop where the hats come out." },
              { "+1.5 dB から始めて、Bypass と比べる。", "Start at +1.5 dB and compare with Bypass." } } } },
    } };
    return t;
}
// "Reveal": a worked answer range
inline Text answerAt (int i)
{
    static const Text a[4] {
        { "例：Threshold は −20〜−22 dB。", "Example: Threshold −20 to −22 dB." },
        { "例：Attack 20〜60 ms、Release 100〜200 ms。", "Example: Attack 20 to 60 ms, Release 100 to 200 ms." },
        { "例：MID は −1.5 dB（−1〜−2 dB）。", "Example: MID −1.5 dB (−1 to −2 dB)." },
        { "例：HIGH は +1.5 dB、LOW は 0 dB。", "Example: HIGH +1.5 dB, LOW 0 dB." } };
    return a[(size_t) juce::jlimit (0, 3, i)];
}
// Flat Instrument: one line per step (** = bold: the control name), and the English short name for the lesson selector.
struct Steps { std::array<Text, 4> s; };
inline const Steps& stepsAt (int i)
{
    static const Steps t[4] {
        { { { { "**Ratio 4・Attack 30・Release 100** は固定", "**Ratio 4 · Attack 30 · Release 100** fixed" },
               { "**Threshold** だけを動かす", "Move **Threshold** only" },
               { "**GR** を 1〜3 dB にする", "Bring **GR** to 1-3 dB" },
               { "**JUDGE** を押す", "Press **JUDGE**" } } } },
        { { { { "**Threshold −21** は固定", "**Threshold −21** fixed" },
               { "**Attack** で頭を通す", "**Attack** lets the head through" },
               { "**Release** で次の拍までに戻す", "**Release** recovers by the next hit" },
               { "**JUDGE** を押す", "Press **JUDGE**" } } } },
        { { { { "コンプは外す（**固定**）", "Compressor is out (**fixed**)" },
               { "**MID** を −1.5 dB 付近に", "**MID** to about −1.5 dB" },
               { "**BYPASS** と聴き比べる", "Compare with **BYPASS**" },
               { "**JUDGE** を押す", "Press **JUDGE**" } } } },
        { { { { "コンプは外す（**固定**）", "Compressor is out (**fixed**)" },
               { "**HIGH** を +1.5 dB 付近に", "**HIGH** to about +1.5 dB" },
               { "**BYPASS** と聴き比べる", "Compare with **BYPASS**" },
               { "**JUDGE** を押す", "Press **JUDGE**" } } } } };
    return t[juce::jlimit (0, 3, i)];
}
inline const char* shortName (int i)
{
    static const char* n[4] { "DRUM BUS / THRESHOLD", "DRUM BUS / ATTACK RELEASE", "BUS EQ / 300 Hz CUT", "BUS EQ / 8 kHz LIFT" };
    return n[juce::jlimit (0, 3, i)];
}
inline const Mission& missionAt (int i) { return missions()[(size_t) juce::jlimit (0, (int) missions().size() - 1, i)]; }
}
