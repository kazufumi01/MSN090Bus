// Copyright (c) Johan Plus Kei, Kazufumi Nishida
#include "PluginProcessor.h"
#include "PluginEditor.h"

using APVTS = juce::AudioProcessorValueTreeState;

BusProcessor::BusProcessor()
    : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                       .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMS", createLayout())
{
    modeA = (int) jpk::lab::ModePrefs::startMode (wrapperType == wrapperType_Standalone);
    uiState.setProperty ("mode", modeA.load(), nullptr);
}

APVTS::ParameterLayout BusProcessor::createLayout()
{
    using namespace juce;
    APVTS::ParameterLayout l;
    auto lab = [] (const char* u) { return AudioParameterFloatAttributes().withLabel (u); };
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::thr, 1 }, "Threshold", NormalisableRange<float> (-60.0f, 0.0f, 0.1f), 0.0f, lab ("dB")));
    NormalisableRange<float> ratioR (1.0f, 20.0f, 0.1f); ratioR.setSkewForCentre (4.0f);
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::ratio, 1 }, "Ratio", ratioR, 1.0f, lab (":1")));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::knee, 1 }, "Knee", NormalisableRange<float> (0.0f, 24.0f, 0.1f), 6.0f, lab ("dB")));
    NormalisableRange<float> atkR (0.1f, 300.0f, 0.1f); atkR.setSkewForCentre (5.0f);
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::attack, 1 }, "Attack", atkR, 10.0f, lab ("ms")));
    NormalisableRange<float> relR (10.0f, 2000.0f, 1.0f); relR.setSkewForCentre (200.0f);
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::release, 1 }, "Release", relR, 150.0f, lab ("ms")));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::makeup, 1 }, "Makeup", NormalisableRange<float> (-12.0f, 24.0f, 0.1f), 0.0f, lab ("dB")));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { pid::bypass, 1 }, "Bypass", false));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { pid::matchLvl, 1 }, "Match Level", true));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::eqLow, 1 }, "EQ Low 80 Hz", NormalisableRange<float> (-6.0f, 6.0f, 0.1f), 0.0f, lab ("dB")));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::eqMid, 1 }, "EQ Mid 300 Hz", NormalisableRange<float> (-6.0f, 6.0f, 0.1f), 0.0f, lab ("dB")));
    l.add (std::make_unique<AudioParameterFloat> (ParameterID { pid::eqHigh, 1 }, "EQ High 8 kHz", NormalisableRange<float> (-6.0f, 6.0f, 0.1f), 0.0f, lab ("dB")));
    return l;
}

bool BusProcessor::isBusesLayoutSupported (const BusesLayout& l) const
{
    return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo()
        && (l.getMainInputChannelSet() == juce::AudioChannelSet::stereo() || l.getMainInputChannelSet() == juce::AudioChannelSet::mono());
}

bool BusProcessor::toolFree (const char* id) const
{
    if (isMyMix()) return true;
    const auto& m = mission();
    const juce::String s (id);
    if (s == pid::thr) return m.freeThr;
    if (s == pid::ratio) return m.freeRatio;
    if (s == pid::knee) return m.freeKnee;
    if (s == pid::attack) return m.freeAttack;
    if (s == pid::release) return m.freeRelease;
    if (s == pid::makeup) return m.freeMakeup;
    if (s == pid::eqLow) return m.freeLow;
    if (s == pid::eqMid) return m.freeMid;
    if (s == pid::eqHigh) return m.freeHigh;
    return true;
}

// the value the audio uses: in Lessons a locked tool is held at the mission value, whatever the host or the knob says
float BusProcessor::effective (const char* id) const
{
    const float v = apvts.getRawParameterValue (id)->load();
    if (isMyMix()) return v;
    const auto& m = mission(); const juce::String s (id);
    if (s == pid::thr && ! m.freeThr) return m.thr;
    if (s == pid::ratio && ! m.freeRatio) return m.ratio;
    if (s == pid::knee && ! m.freeKnee) return m.knee;
    if (s == pid::attack && ! m.freeAttack) return m.attack;
    if (s == pid::release && ! m.freeRelease) return m.release;
    if (s == pid::makeup && ! m.freeMakeup) return m.makeup;
    if (s == pid::eqLow && ! m.freeLow) return m.eqLow;
    if (s == pid::eqMid && ! m.freeMid) return m.eqMid;
    if (s == pid::eqHigh && ! m.freeHigh) return m.eqHigh;
    return v;
}

float BusProcessor::effectiveMakeupDb() const { return effective (pid::makeup); }

jpk::dyn::Params BusProcessor::currentParams() const
{
    auto v = [this] (const char* id) { return (double) effective (id); };
    jpk::dyn::Params p;
    p.threshold = v (pid::thr); p.ratio = v (pid::ratio); p.knee = v (pid::knee);
    p.attack = v (pid::attack); p.release = v (pid::release);
    p.makeup = 0.0;   // makeup is applied by the product (smoothed), outside the core
    return p;
}

void BusProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    for (auto* v : { &vuOutL, &vuOutR, &vuInL, &vuInR, &vuGrNeedle }) v->prepare (sampleRate);
    sr = sampleRate;
    core = std::make_unique<jpk::dyn::Core> (sr);
    core->set (currentParams());
    eq = std::make_unique<jpk::eq::Core> (sr);
    eq->set (eqParams());
    meter.prepare (sr, 6.0);
    lm.prepare (sr);
    const int n = std::max (16, samplesPerBlock);
    inBuf.setSize (2, n); outBuf.setSize (2, n);
    grBuf.assign ((size_t) n, 0.0f);
    makeupGain = juce::Decibels::decibelsToGain (effectiveMakeupDb());
    synth.prepare (sr); synth.setVariation (getStyle());
    ringA.assign ((size_t) (sr * 6.5), 0.0); ringB.assign ((size_t) (sr * 6.5), 0.0);
    for (int c = 0; c < 2; ++c) { kwIn[c].prepare (sr); kwOut[c].prepare (sr); }
    resetLoopLevel();
    for (int i = 0; i < kTrace; ++i) { trGr[(size_t) i] = 0.0f; trIn[(size_t) i] = -90.0f; trOut[(size_t) i] = -90.0f; }
    trPos = 0; trCount = 0; accGr = accIn = accOut = 0.0f;
    demoBuf.setSize (2, n); hitList.reserve (512); fade = 0.0f;
    bypassUsed = false;
    sinceReading = 0;
}

void BusProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    const int n = buffer.getNumSamples();
    const int nCh = buffer.getNumChannels();
    if (core == nullptr || n > inBuf.getNumSamples())   // host sent a bigger block than announced: stay safe and pass through
        return;

    const bool lessons = ! isMyMix();
    {   // host transport (AUTO): the host starts playing -> stop the demo and listen to the track
        bool hp = false;
        if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) hp = pos->getIsPlaying();
        hostPlaying = hp;
        if (hp && ! hostWasPlaying.load() && lessons && autoSrc.load()) { playing = false; trackSrc = true; }
        hostWasPlaying = hp;
    }
    const bool useDemo = lessons && ! trackSrc.load();
    if (useDemo)
    {
        renderDemo (n);   // Lessons: the built-in demo loop replaces the input
        if (! playing.load() && fade <= 0.0f) { buffer.clear(); return; }
        for (int c = 0; c < 2; ++c) inBuf.copyFrom (c, 0, demoBuf, c, 0, n);
    }
    else
    {   // mono in is duplicated to both sides
        inBuf.copyFrom (0, 0, buffer, 0, 0, n);
        inBuf.copyFrom (1, 0, buffer, nCh > 1 ? 1 : 0, 0, n);
    }

    const bool bypass = apvts.getRawParameterValue (pid::bypass)->load() > 0.5f;
    if (lessons && bypass) bypassUsed = true;
    if (bypass)
    {
        for (int c = 0; c < 2; ++c) outBuf.copyFrom (c, 0, inBuf, c, 0, n);
        std::fill (grBuf.begin(), grBuf.begin() + n, 0.0f);
    }
    else
    {
        core->set (currentParams());
        jpk::dyn::Taps taps; taps.gr = grBuf.data();
        core->run (inBuf.getReadPointer (0), inBuf.getReadPointer (1), outBuf.getWritePointer (0), outBuf.getWritePointer (1), n, nullptr, nullptr, taps);

        eq->set (eqParams());   // bus EQ after the compressor (flat = bit exact)
        eq->process (outBuf.getWritePointer (0), outBuf.getWritePointer (1), n);

        // makeup: 20 ms one-pole smoothing; exactly 1.0 (no multiplication) when it is 0 dB
        const float target = juce::Decibels::decibelsToGain (effectiveMakeupDb());
        const float a = (float) std::exp (-1.0 / (0.020 * sr));
        if (makeupGain != 1.0f || target != 1.0f)
        {
            auto* l = outBuf.getWritePointer (0); auto* r = outBuf.getWritePointer (1);
            for (int i = 0; i < n; ++i)
            {
                makeupGain = target + a * (makeupGain - target);
                l[i] *= makeupGain; r[i] *= makeupGain;
            }
            if (std::abs (makeupGain - target) < 1.0e-6f) makeupGain = target;
        }
    }

    meter.push (inBuf.getReadPointer (0), inBuf.getReadPointer (1), outBuf.getReadPointer (0), outBuf.getReadPointer (1), grBuf.data(), n);
    grNow.store (grBuf[(size_t) n - 1]);
    pushTrace (n);
    sinceReading += n;
    if (sinceReading >= (int) (sr * 0.1))
    {
        sinceReading = 0;
        const auto r = meter.result();
        if (lessons && mission().drumsOnly) updateOnsets();
        const juce::SpinLock::ScopedTryLockType tl (readLock);
        if (tl.isLocked()) { lastReading = r; lastOnsets = onsetNow; }
    }
    if (lessons && bypass) resetLoopLevel();
    else if (lessons) measureLoopLevel (n);   // out − in loudness over one whole loop (mission 1-4 / 2-3)

    if (compareHeld.load() && ! bypass && ! lessons)   // the input, brought to the loudness of the output so that "louder" does not win
    {
        lm.measure (outBuf, inBuf, 2, n);
        lm.apply (inBuf, 2, n, apvts.getRawParameterValue (pid::matchLvl)->load() > 0.5f);
        for (int c = 0; c < nCh; ++c) buffer.copyFrom (c, 0, inBuf, std::min (c, 1), 0, n);
    }
    else
        for (int c = 0; c < nCh; ++c) buffer.copyFrom (c, 0, outBuf, std::min (c, 1), 0, n);
}

static const std::initializer_list<const char*> kToolIds { pid::thr, pid::ratio, pid::knee, pid::attack, pid::release, pid::makeup, pid::bypass, pid::eqLow, pid::eqMid, pid::eqHigh };

void BusProcessor::pushTrace (int n)
{
    const int step = std::max (1, (int) (sr * 0.010));
    auto* il = inBuf.getReadPointer (0); auto* ir = inBuf.getReadPointer (1);
    auto* ol = outBuf.getReadPointer (0); auto* orr = outBuf.getReadPointer (1);
    const double kSlow = 1.0 - std::exp (-1.0 / (0.300 * sr));
    for (int i = 0; i < n; ++i)
    {
        const double pi = 0.5 * ((double) il[i] * il[i] + (double) ir[i] * ir[i]), po = 0.5 * ((double) ol[i] * ol[i] + (double) orr[i] * orr[i]);
        msIn += (pi - msIn) * kSlow; msOut += (po - msOut) * kSlow;
        vuInL.process (il[i]); vuInR.process (ir[i]); vuOutL.process (ol[i]); vuOutR.process (orr[i]); vuGrNeedle.process (grBuf[(size_t) i] / meter::kVuDrive);
        accGr = std::max (accGr, grBuf[(size_t) i]);
        accIn = std::max (accIn, std::max (std::abs (il[i]), std::abs (ir[i])));
        accOut = std::max (accOut, std::max (std::abs (ol[i]), std::abs (orr[i])));
        if (++trCount >= step)
        {
            const int p = trPos.load();
            trGr[(size_t) p].store (accGr); trIn[(size_t) p].store (juce::Decibels::gainToDecibels (accIn, -90.0f)); trOut[(size_t) p].store (juce::Decibels::gainToDecibels (accOut, -90.0f));
            trPos.store ((p + 1) % kTrace);
            trCount = 0; accGr = accIn = accOut = 0.0f;
        }
    }
    auto toDb = [] (double ms) { return ms > 1.0e-9 ? (float) (10.0 * std::log10 (ms)) : -90.0f; };
    inRms.store (toDb (msIn)); outRms.store (toDb (msOut)); 
    auto vuDbOf = [] (const meter::VU& l, const meter::VU& r)
    {
        const double a = std::sqrt (0.5 * (l.value() * l.value() + r.value() * r.value()));
        return a > 3.2e-5 ? (float) (20.0 * std::log10 (a)) : -90.0f;
    };
    vuLevel.store (vuDbOf (vuOutL, vuOutR)); vuInLevel.store (vuDbOf (vuInL, vuInR));
    grVu.store ((float) vuGrNeedle.value());
}

void BusProcessor::copyTrace (std::array<float, kTrace>& gr, std::array<float, kTrace>& in, std::array<float, kTrace>& out) const
{
    const int p = trPos.load();
    for (int i = 0; i < kTrace; ++i)
    {
        const size_t k = (size_t) ((p + i) % kTrace);
        gr[(size_t) i] = trGr[k].load(); in[(size_t) i] = trIn[k].load(); out[(size_t) i] = trOut[k].load();
    }
}

void BusProcessor::measureLoopLevel (int n)
{
    const int len = std::min ((int) ringA.size(), synth.loopLength());
    for (int i = 0; i < n; ++i)
    {
        double ea = 0.0, eb = 0.0;
        for (int c = 0; c < 2; ++c)
        {
            const double ya = kwIn[c].process (inBuf.getSample (c, i)), yb = kwOut[c].process (outBuf.getSample (c, i));
            ea += ya * ya; eb += yb * yb;
        }
        if (ringPos >= len) ringPos = 0;
        sumA += ea - ringA[(size_t) ringPos]; sumB += eb - ringB[(size_t) ringPos];
        ringA[(size_t) ringPos] = ea; ringB[(size_t) ringPos] = eb; ++ringPos;
    }
    levelFilled = std::min (len, levelFilled.load() + n);
    if (levelFilled.load() >= len && sumA > 1.0e-9 && sumB > 1.0e-9)
        levelDiff = (float) (10.0 * std::log10 (std::max (1.0e-12, sumB) / std::max (1.0e-12, sumA)));
}

void BusProcessor::resetTools()
{
    const auto& m = mission();
    auto put = [this] (const char* id, float plain) { if (auto* q = apvts.getParameter (id)) q->setValueNotifyingHost (q->convertTo0to1 (plain)); };
    put (pid::thr, m.thr); put (pid::ratio, m.ratio); put (pid::knee, m.knee);
    put (pid::attack, m.attack); put (pid::release, m.release); put (pid::makeup, m.makeup);
    put (pid::eqLow, m.eqLow); put (pid::eqMid, m.eqMid); put (pid::eqHigh, m.eqHigh);
    if (auto* q = apvts.getParameter (pid::bypass)) q->setValueNotifyingHost (0.0f);
    hints.reset(); hasJudged = judgedStale = revealed = false; judgePendingAt = 0.0; bypassUsed = false; resetPending = true;
}

void BusProcessor::setMode (jpk::lab::Mode m)
{
    if (m == getMode()) return;
    compareHeld = false;
    if (m == jpk::lab::Mode::Lessons)
    {
        jpk::lab::MyMixSnapshot::save (apvts, uiState, kToolIds);
        modeA = 1; uiState.setProperty ("mode", 1, nullptr);
        resetTools();
    }
    else
    {
        modeA = 0; uiState.setProperty ("mode", 0, nullptr);
        playing = false; hasJudged = false;
        jpk::lab::MyMixSnapshot::restore (apvts, uiState);
    }
}

void BusProcessor::setMission (int idx)
{
    idx = juce::jlimit (0, (int) bm::missions().size() - 1, idx);
    uiState.setProperty ("mission", idx, nullptr); missionA = idx;
    resetTools();
}

void BusProcessor::setStyle (int s)
{
    s = juce::jlimit (0, StemSynth::kNumVariations - 1, s);
    uiState.setProperty ("style", s, nullptr); styleA = s;
    resetTools();
}

void BusProcessor::retry() { resetTools(); }

void BusProcessor::openHint()
{
    if (! hints.canOpenMore()) return;
    progress.noteHints (mission().code, hints.openNext());
}

// ---- demo source (audio thread). Product-side level variation: the second bar of the loop is 4 dB lower, so there is something to compress.
void BusProcessor::renderDemo (int n)
{
    if (restartDemo.exchange (false) || resetPending.exchange (false) || synth.currentVariation() != styleA.load())
    {
        synth.setVariation (styleA.load()); synth.resetPosition(); meter.reset(); lm.reset(); resetLoopLevel(); fade = 0.0f;
    }
    const bool drums = mission().drumsOnly;
    // Demo level 2026-12-17 (average -18 / peak -6 dBFS, jpk-lab-core DemoLevel.h rule): -5 dB (all four stems) / -7 dB (drums) from the old 0.5 / 0.7.
    // The mission thresholds in Missions.h were moved down by the same amount: change one, change the other.
    const float scale = drums ? 0.3124f : 0.2812f;
    const float step = 1.0f / (float) (0.020 * sr), tgt = playing.load() ? 1.0f : 0.0f;
    const int len = synth.loopLength(); const long long pos0 = synth.position();
    auto* dl = demoBuf.getWritePointer (0); auto* dr = demoBuf.getWritePointer (1);
    float l[4], r[4];
    for (int i = 0; i < n; ++i)
    {
        fade += juce::jlimit (-step, step, tgt - fade);
        synth.getSampleFrame (i, l, r);
        const float sl = drums ? l[0] + l[2] : l[0] + l[1] + l[2] + l[3];
        const float sr_ = drums ? r[0] + r[2] : r[0] + r[1] + r[2] + r[3];
        const float g = scale * fade * (((pos0 + i) % len) >= len / 2 ? 0.631f : 1.0f);
        dl[i] = sl * g; dr[i] = sr_ * g;
    }
    if (playing.load() || fade > 0.0f) synth.advance (n);
}

// kick hits (the beat grid) in meter-sample numbers for the last ~6 s
void BusProcessor::updateOnsets()
{
    hitList.clear();
    const long long now = (long long) meter.position(), len = synth.loopLength();
    const int v = synth.currentVariation();
    const double beatS = 60.0 / StemSynth::kBpms[v];
    const long long startAbs = now - synth.position();
    for (int k = -3; k <= 1; ++k)
        for (double b : StemSynth::kKickBeats[v])
        {
            if (b < 0.0) continue;
            const long long a = startAbs + k * len + (long long) std::llround (b * beatS * sr);
            if (a >= 0 && a <= now) hitList.push_back ((uint64_t) a);
        }
    onsetNow = meter.onsets (hitList);
}

jpk::lab::ScoreResult BusProcessor::currentScore() const
{
    using namespace jpk::lab;
    const auto r = reading(); const auto on = onsetReading(); const auto& m = mission();
    const float s = toleranceScale (getLevel());
    const bool bypass = apvts.getRawParameterValue (pid::bypass)->load() > 0.5f;
    std::vector<Criterion> c; bool valid = r.valid;
    for (const auto& g : m.goals)
    {
        Criterion k; k.name = g.name; k.unit = g.unit; k.reference = g.ref; k.tolerance = g.tol * s;
        switch (g.m)
        {
            case bm::Metric::GRpk:        k.yours = r.grPk; break;
            case bm::Metric::HeadThrough: k.yours = on.headThrough; valid = valid && on.valid; break;
            case bm::Metric::Recovery:    k.yours = on.recoveryDb;   valid = valid && on.valid; break;
            case bm::Metric::EqLow:       k.yours = (float) jpk::eq::responseDb (eqParams(), 48000.0, 30.0);   break;   // exact response of the EQ (same code as the audio) at fixed points: shelf plateaus (30 Hz / 16 kHz) and the bell centre; 48 kHz, so the result does not depend on the host rate
            case bm::Metric::EqMid:       k.yours = (float) jpk::eq::responseDb (eqParams(), 48000.0, 300.0);  break;
            case bm::Metric::EqHigh:      k.yours = (float) jpk::eq::responseDb (eqParams(), 48000.0, 16000.0); break;
        }
        c.push_back (k);
    }
    if (m.needsBypass)
    {
        Criterion k; k.name = { "Bypassで聴き比べた", "Compared with Bypass" }; k.unit = ""; k.reference = 1.0f; k.tolerance = 0.5f;
        k.yours = bypassUsed.load() ? 1.0f : 0.0f; c.push_back (k);
    }
    return ScoreResult::from (c, valid);
}

void BusProcessor::judge()
{
    const auto sc = currentScore();
    judgePendingAt = 0.0;
    if (! sc.valid) { hasJudged = false; return; }
    judged = sc; hasJudged = true; judgedStale = false;
    if (judged.valid && judged.passed) progress.markPassed (mission().code);
}

std::vector<jpk::lab::GuideItem> BusProcessor::guideItems() const
{
    using jpk::lab::GuideItem; using jpk::lab::Lamp; using T = jpk::lab::Text;
    std::vector<GuideItem> g;
    const auto r = reading();
    const bool ok = r.valid;
    const int role = getRole();
    const bool busLike = role == (int) jpk::lab::Role::Bus || role == (int) jpk::lab::Role::Mix;
    const float ratio = apvts.getRawParameterValue (pid::ratio)->load();
    const float atk = apvts.getRawParameterValue (pid::attack)->load();
    auto num = [] (float v, int d, const char* u) { return juce::String (v, d) + (u[0] ? juce::String (" ") + u : juce::String()); };

    {   // gain reduction (provisional thresholds)
        GuideItem it { T { "GR（ピーク）", "GR (peak)" }, ok ? num (r.grPk, 1, "dB") : juce::String(), Lamp::Off, {} };
        if (ratio <= 1.0f) { it.reason = T { "Ratio 1:1 は何もしていません", "Ratio 1:1 does nothing" }; }
        else if (ok)
        {
            const float y = busLike ? 3.0f : 6.0f, rd = busLike ? 5.0f : 10.0f;
            if (r.grPk > rd)      { it.lamp = Lamp::Red;    it.reason = busLike ? T { "バスで5 dBを超える圧縮。かかりすぎかも", "Over 5 dB on a bus: probably too much" } : T { "10 dBを超える圧縮。かかりすぎかも", "Over 10 dB: probably too much" }; }
            else if (r.grPk > y)  { it.lamp = Lamp::Yellow; it.reason = busLike ? T { "バスで3 dBを超えています", "Over 3 dB on a bus" } : T { "6 dBを超えています", "Over 6 dB" }; }
            else                  { it.lamp = Lamp::Green; }
        }
        g.push_back (it);
    }
    {   // how much of the time it works
        GuideItem it { T { "圧縮している時間", "Time compressing" }, ok ? num (r.activePct, 0, "%") : juce::String(), Lamp::Off, {} };
        if (ok && ratio > 1.0f)
        {
            if (r.activePct > 98.0f)      { it.lamp = Lamp::Red;    it.reason = T { "ほぼ常時かかっています。Thresholdを上げる", "Almost always on: raise Threshold" }; }
            else if (r.activePct > 90.0f) { it.lamp = Lamp::Yellow; it.reason = T { "ほとんどの時間かかっています", "On most of the time" }; }
            else                          { it.lamp = Lamp::Green; }
        }
        g.push_back (it);
    }
    {   // bus EQ: the rule of thumb is a touch, +-1 to 2 dB
        const float lo = apvts.getRawParameterValue (pid::eqLow)->load(), mi = apvts.getRawParameterValue (pid::eqMid)->load(), hi = apvts.getRawParameterValue (pid::eqHigh)->load();
        const float mx = std::max ({ std::abs (lo), std::abs (mi), std::abs (hi) });
        GuideItem it { T { "バスEQの動かし量", "Bus EQ amount" }, num (mx, 1, "dB"), Lamp::Off, {} };
        if (mx > 3.0f)      { it.lamp = Lamp::Red;    it.reason = T { "バスで3 dB超。トラックのEQで直す方が安全", "Over 3 dB on a bus: fix it on the track instead" }; }
        else if (mx > 2.0f) { it.lamp = Lamp::Yellow; it.reason = T { "バスは±2 dB以内が目安", "On a bus, stay within about 2 dB" }; }
        else                { it.lamp = Lamp::Green; }
        g.push_back (it);
    }
    if ((role == (int) jpk::lab::Role::Kick || role == (int) jpk::lab::Role::Snare) && ok && ratio > 1.0f && atk < 5.0f && r.grPk > 2.0f)
        g.push_back ({ T { "Attack", "Attack" }, num (atk, 1, "ms"), Lamp::Yellow, T { "Kick/Snareで速いAttack：頭のパンチが削れます", "Fast attack on kick/snare: the punch is lost" } });
    return g;
}

void BusProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    juce::ValueTree root ("MSN090Bus");
    root.appendChild (apvts.copyState(), nullptr);
    root.appendChild (uiState.createCopy(), nullptr);
    if (auto xml = root.createXml()) copyXmlToBinary (*xml, dest);
}

void BusProcessor::setStateInformation (const void* data, int size)
{
    auto xml = getXmlFromBinary (data, size);
    if (xml == nullptr) return;
    auto root = juce::ValueTree::fromXml (*xml);
    auto p = root.getChildWithName (apvts.state.getType());
    if (p.isValid()) apvts.replaceState (p);
    auto ui = root.getChildWithName ("UI");
    if (ui.isValid()) uiState.copyPropertiesFrom (ui, nullptr);
    // My Mix is what a DAW session opens in (also when it was saved in Lessons: your values come back from the snapshot).
    const auto startMode = jpk::lab::ModePrefs::startMode (wrapperType == wrapperType_Standalone);
    modeA = (int) startMode; uiState.setProperty ("mode", (int) startMode, nullptr);
    compareHeld = false; playing = false; trackSrc = false;
    autoSrc = (bool) uiState.getProperty ("autoSrc", true);
    missionA = juce::jlimit (0, 3, (int) uiState.getProperty ("mission", 0));
    styleA = juce::jlimit (0, StemSynth::kNumVariations - 1, (int) uiState.getProperty ("style", 0));
    if (startMode == jpk::lab::Mode::MyMix) jpk::lab::MyMixSnapshot::restore (apvts, uiState);
    else if (! jpk::lab::MyMixSnapshot::has (uiState)) jpk::lab::MyMixSnapshot::save (apvts, uiState, kToolIds);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new BusProcessor(); }
