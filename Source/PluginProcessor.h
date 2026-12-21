// Copyright (c) Johan Plus Kei, Kazufumi Nishida
#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include "MeterDSP.h"
#include "Compressor.h"
#include "EqCore.h"
#include "DynMeter.h"
#include "LevelMatch.h"
#include "LabMission.h"
#include "MyMix.h"
#include "StemSynth.h"
#include "Missions.h"

namespace pid
{
static const char* thr      = "thr";
static const char* ratio    = "ratio";
static const char* knee     = "knee";
static const char* attack   = "attack";
static const char* release  = "release";
static const char* makeup   = "makeup";
static const char* bypass   = "bypass";
static const char* matchLvl = "matchLvl";
static const char* eqLow    = "eqLow";    // low shelf 80 Hz   (bus EQ)
static const char* eqMid    = "eqMid";    // bell 300 Hz, Q 0.8
static const char* eqHigh   = "eqHigh";   // high shelf 8 kHz
}

class BusProcessor : public juce::AudioProcessor
{
public:
    BusProcessor();
    ~BusProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    juce::AudioProcessorValueTreeState apvts;
    juce::ValueTree uiState { "UI" };

    // My Mix = a real compressor on your own track. Lessons = the 7 missions on a built-in demo loop.
    jpk::lab::Mode getMode() const { return modeA.load() == 0 ? jpk::lab::Mode::MyMix : jpk::lab::Mode::Lessons; }
    bool isMyMix() const { return modeA.load() == 0; }
    void setMode (jpk::lab::Mode m);
    int getRole() const { return (int) uiState.getProperty ("role", 0); }
    void setRole (int r) { uiState.setProperty ("role", juce::jlimit (0, jpk::lab::kNumRoles - 1, r), nullptr); }
    std::vector<jpk::lab::GuideItem> guideItems() const;   // message thread
    std::atomic<bool> compareHeld { false };               // hold = hear the input, level matched

    bool isJapanese() const { return (bool) uiState.getProperty ("ja", true); }
    void setJapanese (bool ja) { uiState.setProperty ("ja", ja, nullptr); }

    // ---- Lessons (message thread unless noted) ----
    int getMission() const { return missionA.load(); }
    void setMission (int idx);
    int getStyle() const { return styleA.load(); }
    void setStyle (int s);                       // another demo loop; tools go back to the start values
    void retry();                                // same material, tools back to the start values
    int getLevel() const { return jpk::lab::clampLevel ((int) uiState.getProperty ("level", 0)); }
    void setLevel (int l) { uiState.setProperty ("level", jpk::lab::clampLevel (l), nullptr); hasJudged = false; }
    bool isPlaying() const { return playing.load(); }
    // SOURCE (Lessons): DEMO = the built-in loop, TRACK = the DAW input. AUTO: when the host starts playing, the demo stops and TRACK is used.
    // The host play state comes from AudioPlayHead::getPosition()->getIsPlaying(). Not verified in Ableton Live yet.
    bool isTrackSource() const { return trackSrc.load(); }
    void setTrackSource (bool t) { if (t) playing = false; trackSrc = t; hasJudged = false; }
    bool isAutoSource() const { return autoSrc.load(); }
    void setAutoSource (bool a) { autoSrc = a; uiState.setProperty ("autoSrc", a, nullptr); }
    bool isHostPlaying() const { return hostPlaying.load(); }
    void setPlaying (bool p) { if (p) trackSrc = false; if (p && ! playing.load()) restartDemo = true; playing = p; }   // pressing PLAY means DEMO
    const bm::Mission& mission() const { return bm::missionAt (getMission()); }
    bool toolFree (const char* id) const;        // false = locked by the mission (Lessons only)
    jpk::lab::ScoreResult currentScore() const;  // from what is measured now
    void judge();                                // takes the snapshot shown in the result window
    jpk::lab::ScoreResult judged; bool hasJudged = false;
    bool judgedStale = false, revealed = false;
    double judgePendingAt = 0.0, lastToolChange = 0.0;   // ms (Time::getMillisecondCounterHiRes)
    bool isLiveScore() const { return (bool) uiState.getProperty ("liveScore", false); }
    void setLiveScore (bool b) { uiState.setProperty ("liveScore", b, nullptr); }
    jpk::lab::HintLadder hints;
    void openHint();
    jpk::lab::Progress& getProgress() { return progress; }
    bool bypassWasUsed() const { return bypassUsed.load(); }
    float levelDiffDb() const { return levelDiff.load(); }   // dB, out − in, K-weighted, over exactly one loop of the demo
    bool levelDiffValid() const { return levelFilled.load() >= synth.loopLength(); }

    /** Message thread: the latest numbers (published by the audio thread about 10 times a second). */
    jpk::dyn::DynMeter::Result reading() const
    {
        jpk::dyn::DynMeter::Result r;
        { const juce::SpinLock::ScopedLockType sl (readLock); r = lastReading; }
        if (r.valid && ! signalInWindow()) r.valid = false;   // silence: show "—", not zeros or old numbers
        return r;
    }
    /** True when the last 6 s held sound above −70 dBFS (peak). */
    bool signalInWindow() const { for (int i = 0; i < kTrace; ++i) if (trIn[(size_t) i].load() > -70.0f) return true; return false; }
    float grNowDb() const { return grNow.load(); }
    float grVuDb() const { return grVu.load(); }   // gain reduction with VU needle ballistics
    /** Levels for the always-on meters (dBFS). RMS: 300 ms; VU: 65 ms time constant on the output (0 VU = −18 dBFS RMS). −90 when silent. */
    float inRmsDb() const { return inRms.load(); }
    float outRmsDb() const { return outRms.load(); }
    float vuDb() const { return vuLevel.load(); }
    float vuInDb() const { return vuInLevel.load(); }
    /** Peak (dBFS) of the newest `steps` 10 ms trace steps. */
    float recentPeakDb (bool output, int steps = 4) const
    {
        float m = -90.0f; const int p = trPos.load();
        for (int i = 1; i <= steps; ++i) { const auto k = (size_t) ((p + kTrace - i) % kTrace); m = std::max (m, (output ? trOut : trIn)[k].load()); }
        return m;
    }
    /** The bus EQ as the audio uses it (locks applied): low shelf 80 Hz, bell 300 Hz Q 0.8, high shelf 8 kHz. */
    jpk::eq::Params eqParams() const
    {
        jpk::eq::Params p;
        p.b[0] = { 80.0, (double) effective (pid::eqLow), 0.71 };
        p.b[1] = { 300.0, (double) effective (pid::eqMid), 0.8 };
        p.b[2] = { 3000.0, 0.0, 1.0 };   // unused band
        p.b[3] = { 8000.0, (double) effective (pid::eqHigh), 0.71 };
        return p;
    }
    float effective2 (const char* id) const { return effective (id); }   // the value the audio uses (locks applied)
    float latestInputDb() const { return trIn[(size_t) ((trPos.load() + kTrace - 1) % kTrace)].load(); }
    /** Message thread: the last 6 s in 10 ms steps, oldest first. in/out: peak level dBFS, gr: largest gain reduction dB. */
    static constexpr int kTrace = 600;
    void copyTrace (std::array<float, kTrace>& gr, std::array<float, kTrace>& in, std::array<float, kTrace>& out) const;
    jpk::dyn::DynMeter::OnsetResult onsetReading() const { const juce::SpinLock::ScopedLockType sl (readLock); return lastOnsets; }

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
    jpk::dyn::Params currentParams() const;
    float effectiveMakeupDb() const;
    float effective (const char* id) const;      // parameter value with the mission's locks applied
    void resetTools();
    void renderDemo (int n);
    void updateOnsets();
    void pushTrace (int n);

    std::atomic<int> modeA { 0 }, missionA { 0 }, styleA { 0 };
    double sr = 48000.0;
    std::unique_ptr<jpk::dyn::Core> core;
    std::unique_ptr<jpk::eq::Core> eq;
    jpk::dyn::DynMeter meter;
    jpk::LevelMatch lm;
    juce::AudioBuffer<float> inBuf, outBuf, demoBuf;
    std::vector<float> grBuf;
    float makeupGain = 1.0f;
    int sinceReading = 0;
    mutable juce::SpinLock readLock;
    jpk::dyn::DynMeter::Result lastReading;
    std::atomic<float> grNow { 0.0f }, grVu { 0.0f };
    meter::VU vuGrNeedle;
    std::atomic<float> inRms { -90.0f }, outRms { -90.0f }, vuLevel { -90.0f }, vuInLevel { -90.0f };
    double msIn = 0.0, msOut = 0.0;
    meter::VU vuOutL, vuOutR, vuInL, vuInR;   // needle: 300 ms mechanical VU model (MeterDSP)
    jpk::dyn::DynMeter::OnsetResult lastOnsets, onsetNow;
    StemSynth synth;
    std::vector<uint64_t> hitList;
    std::atomic<bool> trackSrc { false }, autoSrc { true }, hostPlaying { false }, hostWasPlaying { false };
    std::atomic<bool> playing { false }, restartDemo { false }, bypassUsed { false }, resetPending { false };
    float fade = 0.0f;
    std::array<std::atomic<float>, kTrace> trGr, trIn, trOut;
    std::atomic<int> trPos { 0 };
    int trCount = 0; float accGr = 0.0f, accIn = 0.0f, accOut = 0.0f;
    std::vector<double> ringA, ringB; double sumA = 0.0, sumB = 0.0; int ringPos = 0;
    std::atomic<int> levelFilled { 0 }; std::atomic<float> levelDiff { 0.0f };
    meter::KWeighting kwIn[2], kwOut[2];
    void measureLoopLevel (int n);
    void resetLoopLevel() { std::fill (ringA.begin(), ringA.end(), 0.0); std::fill (ringB.begin(), ringB.end(), 0.0); sumA = sumB = 0.0; ringPos = 0; levelFilled = 0; levelDiff = 0.0f; for (int c = 0; c < 2; ++c) { kwIn[c].reset(); kwOut[c].reset(); } }
    jpk::lab::Progress progress { uiState, "MSN090Bus" };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BusProcessor)
};
