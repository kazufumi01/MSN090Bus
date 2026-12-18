// Copyright (c) Johan Plus Kei, Kazufumi Nishida
#include "PluginEditor.h"

using namespace jpk::flat;

namespace
{
juce::String u8 (const char* s) { return juce::String::fromUTF8 (s); }
juce::String num (double v, int d) { return d <= 0 ? juce::String (juce::roundToInt (v)) : juce::String (v, d); }
const juce::String kMinus = juce::String::fromUTF8 ("\xe2\x88\x92");
juce::String signedNum (double v, int d) { return (v < -0.0001 ? kMinus : juce::String()) + juce::String (std::abs (v), d); }
juce::String fmtDb (float v) { return v <= -89.0f ? juce::String::fromUTF8 ("\xe2\x80\x94") : signedNum (v, 1); }

// static transfer curve (output dB for an input dB) with a soft knee
float curveOut (float x, float T, float R, float W)
{
    if (R <= 1.0f) return x;
    if (W > 0.0f && x > T - 0.5f * W && x < T + 0.5f * W) { const float d = x - T + 0.5f * W; return x + (1.0f / R - 1.0f) * d * d / (2.0f * W); }
    return x <= T ? x : T + (x - T) / R;
}
const char* levelShort (int l) { static const char* n[3] { "BEG", "INT", "ADV" }; return n[juce::jlimit (0, 2, l)]; }
}

//==============================================================================
void TraceView::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat();
    g.setColour (col::panel); g.fillRect (r);
    drawCaps (g, "LEVEL (dBFS) / GAIN REDUCTION (dB)", { 16, 16, getWidth() - 32, 14 });
    plot = { r.getX() + 52.0f, r.getY() + 72.0f, r.getWidth() - 52.0f - 150.0f, r.getHeight() - 72.0f - 52.0f };
    const auto a = plot;
    auto yOf = [&] (float db) { return a.getBottom() - a.getHeight() * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f); };
    for (int db = -60; db <= 0; db += 12)
    {
        g.setColour (col::ring); g.fillRect (a.getX(), yOf ((float) db) - 0.5f, a.getWidth(), 1.0f);
        g.setColour (col::sub); g.setFont (sans (11.0f));
        g.drawText (db == 0 ? "0" : kMinus + juce::String (-db), juce::Rectangle<float> (a.getX() - 46.0f, yOf ((float) db) - 7.0f, 40.0f, 14.0f).toNearestInt(), juce::Justification::centredRight, false);
    }
    const float dx = a.getWidth() / (float) (BusProcessor::kTrace - 1);
    {   // input silhouette (data colour, fill .22) and the output line on top (1.8 px)
        juce::Path fill; fill.startNewSubPath (a.getX(), a.getBottom());
        for (int i = 0; i < BusProcessor::kTrace; ++i) fill.lineTo (a.getX() + dx * (float) i, yOf (in[(size_t) i]));
        fill.lineTo (a.getRight(), a.getBottom()); fill.closeSubPath();
        g.setColour (col::data.withAlpha (0.22f)); g.fillPath (fill);
    }
    {   // GR: hangs from the top (0 dB), same scale as the level axis
        juce::Path gl, gf; gf.startNewSubPath (a.getX(), a.getY());
        for (int i = 0; i < BusProcessor::kTrace; ++i)
        {
            const float x = a.getX() + dx * (float) i, y = yOf (-juce::jlimit (0.0f, 60.0f, gr[(size_t) i]));
            if (i == 0) gl.startNewSubPath (x, y); else gl.lineTo (x, y);
            gf.lineTo (x, y);
        }
        gf.lineTo (a.getRight(), a.getY()); gf.closeSubPath();
        g.setColour (col::gr.withAlpha (0.16f)); g.fillPath (gf);
        g.setColour (col::gr); g.strokePath (gl, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved));
    }
    {
        juce::Path p;
        for (int i = 0; i < BusProcessor::kTrace; ++i) { const float x = a.getX() + dx * (float) i, y = yOf (out[(size_t) i]); if (i == 0) p.startNewSubPath (x, y); else p.lineTo (x, y); }
        g.setColour (col::data); g.strokePath (p, juce::PathStrokeType (1.8f));
    }
    if (showCurve)   // transfer curve, same dB per pixel on both axes (a square at the left of the plot)
    {
        const float T = proc.effective2 (pid::thr), R = proc.effective2 (pid::ratio), W = proc.effective2 (pid::knee);
        const float sq = a.getHeight();
        auto xOf = [&] (float db) { return a.getX() + sq * juce::jlimit (0.0f, 1.0f, (db + 60.0f) / 60.0f); };
        g.setColour (col::sub.withAlpha (0.35f)); g.drawLine (xOf (-60.0f), yOf (-60.0f), xOf (0.0f), yOf (0.0f), 1.0f);
        juce::Path cp;
        for (int d = -60; d <= 0; ++d) { const float x = xOf ((float) d), y = yOf (curveOut ((float) d, T, R, W)); if (d == -60) cp.startNewSubPath (x, y); else cp.lineTo (x, y); }
        g.setColour (col::text.withAlpha (0.85f)); g.strokePath (cp, juce::PathStrokeType (1.5f));
        const float li = juce::jlimit (-60.0f, 0.0f, proc.latestInputDb());
        if (li > -59.0f) drawDot (g, xOf (li), yOf (curveOut (li, T, R, W)), 7.0f, col::text);
        g.setColour (col::sub); g.setFont (sans (11.0f));   // below the plot, clear of both lines
        g.drawText (u8 ("IN dB \xe2\x86\x92"), juce::Rectangle<float> (a.getX() + sq - 100.0f, a.getBottom() + 6.0f, 100.0f, 14.0f).toNearestInt(), juce::Justification::centredRight, false);
    }
    // threshold: amber dashed line (drag it when the tool is free)
    const float thr = proc.effective2 (pid::thr), ty = yOf (thr);
    const bool free = proc.toolFree (pid::thr);
    {
        juce::Path dash, tl; const float pat[] { 6.0f, 4.0f };
        tl.startNewSubPath (a.getX(), ty); tl.lineTo (a.getRight(), ty);
        juce::PathStrokeType (1.2f).createDashedStroke (dash, tl, pat, 2);
        g.setColour (col::target.withAlpha (free ? 1.0f : 0.5f)); g.fillPath (dash);
        g.setFont (sans (11.0f));
        g.setColour (col::panel.withAlpha (0.8f)); g.fillRect (a.getRight() - 96.0f, ty - 18.0f, 94.0f, 15.0f);
        g.setColour (col::target.withAlpha (free ? 1.0f : 0.5f));
        g.drawText ("Threshold " + signedNum (thr, 0), juce::Rectangle<float> (a.getRight() - 140.0f, ty - 17.0f, 136.0f, 14.0f).toNearestInt(), juce::Justification::centredRight, false);
    }
    // IN / GR / OUT vertical meters on the same axis (0 to -60 dB)
    {
        auto f = [] (float db) { return (db + 60.0f) / 60.0f; };
        std::vector<VBar> bars;
        bars.push_back ({ fmtDb (proc.inRmsDb()), "IN", "dBFS", f (proc.inRmsDb()), false, col::text });
        const float g1 = juce::jlimit (0.0f, 60.0f, proc.grNowDb());
        bars.push_back ({ g1 < 0.05f ? juce::String ("0.0") : kMinus + juce::String (g1, 1), "GR", "dB", g1 / 60.0f, true, col::gr });
        bars.push_back ({ fmtDb (proc.outRmsDb()), "OUT", "dBFS", f (proc.outRmsDb()), false, col::text });
        drawVBars (g, a.getRight() + 28.0f, a.getY(), a.getBottom(), bars);
    }
}

float TraceView::thresholdY() const
{
    const float thr = proc.effective2 (pid::thr);
    return plot.getBottom() - plot.getHeight() * juce::jlimit (0.0f, 1.0f, (thr + 60.0f) / 60.0f);
}
void TraceView::mouseMove (const juce::MouseEvent& e)
{
    setMouseCursor (proc.toolFree (pid::thr) && std::abs (e.position.y - thresholdY()) < 9.0f && e.position.x > plot.getX() ? juce::MouseCursor::UpDownResizeCursor : juce::MouseCursor::NormalCursor);
}
void TraceView::mouseDown (const juce::MouseEvent& e)
{
    dragging = proc.toolFree (pid::thr) && std::abs (e.position.y - thresholdY()) < 9.0f;
    if (dragging) if (auto* pr = proc.apvts.getParameter (pid::thr)) pr->beginChangeGesture();
}
void TraceView::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging || plot.getHeight() <= 0.0f) return;
    const float db = juce::jlimit (-60.0f, 0.0f, -60.0f + 60.0f * (plot.getBottom() - e.position.y) / plot.getHeight());
    if (auto* pr = proc.apvts.getParameter (pid::thr)) pr->setValueNotifyingHost (pr->convertTo0to1 (db));
}
void TraceView::mouseUp (const juce::MouseEvent&)
{
    if (dragging) if (auto* pr = proc.apvts.getParameter (pid::thr)) pr->endChangeGesture();
    dragging = false;
}
void TraceView::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (proc.toolFree (pid::thr) && std::abs (e.position.y - thresholdY()) < 9.0f)
        if (auto* pr = proc.apvts.getParameter (pid::thr)) { pr->beginChangeGesture(); pr->setValueNotifyingHost (pr->convertTo0to1 (0.0f)); pr->endChangeGesture(); }
}

//==============================================================================
void CurveView::paint (juce::Graphics& g)
{
    // Bus EQ response (what the audio does: same biquads), 20 Hz to 20 kHz, +-6 dB. The shaded band is the bus rule of thumb: stay within +-2 dB.
    const auto r = getLocalBounds().toFloat();
    g.setColour (col::panel); g.fillRect (r);
    drawCaps (g, "BUS EQ (dB)", { 16, 16, 200, 14 });
    const juce::Rectangle<float> a (r.getX() + 52.0f, r.getY() + 40.0f, r.getWidth() - 52.0f - 24.0f, r.getHeight() - 40.0f - 30.0f);
    auto xOf = [&] (double f) { return a.getX() + a.getWidth() * (float) (std::log10 (f / 20.0) / 3.0); };
    auto yOf = [&] (double db) { return a.getCentreY() - a.getHeight() * 0.5f * (float) (db / 6.0); };
    g.setColour (col::data.withAlpha (0.08f)); g.fillRect (a.getX(), yOf (2.0), a.getWidth(), yOf (-2.0) - yOf (2.0));
    g.setFont (sans (11.0f));
    for (int db = -6; db <= 6; db += 3)
    {
        g.setColour (db == 0 ? col::line : col::ring); g.fillRect (a.getX(), yOf (db) - 0.5f, a.getWidth(), 1.0f);
        g.setColour (col::sub);
        g.drawText (db > 0 ? "+" + juce::String (db) : (db < 0 ? kMinus + juce::String (-db) : juce::String ("0")), juce::Rectangle<float> (a.getX() - 46.0f, yOf (db) - 7.0f, 40.0f, 14.0f).toNearestInt(), juce::Justification::centredRight, false);
    }
    for (double f : { 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0, 10000.0, 20000.0 })
    {
        g.setColour (col::ring); g.fillRect (xOf (f) - 0.5f, a.getY(), 1.0f, a.getHeight());
        g.setColour (col::sub);
        g.drawText (f >= 1000.0 ? juce::String (f / 1000.0, 0) + "k" : juce::String ((int) f), juce::Rectangle<float> (xOf (f) - 20.0f, a.getBottom() + 4.0f, 40.0f, 14.0f).toNearestInt(), juce::Justification::centred, false);
    }
    const auto p = proc.eqParams();
    juce::Path path;
    for (int i = 0; i <= 240; ++i)
    {
        const double f = 20.0 * std::pow (1000.0, i / 240.0);
        const double d = jpk::eq::responseDb (p, 48000.0, f);
        const float x = xOf (f), y = yOf (juce::jlimit (-6.0, 6.0, d));
        if (i == 0) path.startNewSubPath (x, y); else path.lineTo (x, y);
    }
    g.setColour (col::data); g.strokePath (path, juce::PathStrokeType (1.8f));
    const struct { double f; int band; const char* id; } pts[] { { 80.0, 0, pid::eqLow }, { 300.0, 1, pid::eqMid }, { 8000.0, 3, pid::eqHigh } };
    for (const auto& q : pts)
        drawDot (g, xOf (q.f), yOf (juce::jlimit (-6.0, 6.0, p.b[(size_t) q.band].gainDb)), 8.0f, proc.toolFree (q.id) ? col::target : col::sub);
}

//==============================================================================
BusView::BusView (BusProcessor& p) : proc (p), trace (p), curve (p)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (trace); addAndMakeVisible (curve);
    for (auto* b : std::initializer_list<juce::Component*> { &bypassBtn, &matchBtn, &picker, &prevBtn, &nextBtn, &retryBtn, &langBtn, &modeLessonBtn, &modeMyBtn,
                                                              &levelBtn[0], &levelBtn[1], &levelBtn[2], &stopBtn, &demoBtn, &trackBtn, &songBtn, &hintBtn, &compareBtn, &roleBtn,
                                                              &judgeBtn, &revealBtn, &liveBtn, &curveBtn, &helpBtn, &vuBtn[0], &vuBtn[1], &vuBtn[2], &zoom, &credit })
        addAndMakeVisible (b);
    addAndMakeVisible (help);

    curveBtn.setClickingTogglesState (true); curveBtn.setToggleState (true, juce::dontSendNotification);
    curveBtn.onClick = [this] { curveShown = curveBtn.getToggleState(); trace.setCurveShown (curveShown); };
    helpBtn.setClickingTogglesState (true); helpBtn.setToggleState (true, juce::dontSendNotification);
    helpBtn.onClick = [this] { helpOn = helpBtn.getToggleState(); help.hide(); repaint(); };
    for (int k = 0; k < 3; ++k)
    {
        vuBtn[k].setToggleState (k == vuSrc, juce::dontSendNotification); vuBtn[k].setShowDot (false); vuBtn[k].setTracking (0.06f);
        vuBtn[k].onClick = [this, k] { vuSrc = k; for (int m = 0; m < 3; ++m) vuBtn[m].setToggleState (m == k, juce::dontSendNotification); repaint (vuArea); };
    }
    prevBtn.setIcon (FB::Icon::Prev); nextBtn.setIcon (FB::Icon::Next); retryBtn.setIcon (FB::Icon::Retry);
    picker.onSelect = [this] (int i) { if (i != proc.getMission()) { proc.setMission (i); refreshTexts(); } };
    retryBtn.onClick = [this] { proc.retry(); refreshTexts(); };
    prevBtn.onClick  = [this] { if (proc.getMission() > 0) { proc.setMission (proc.getMission() - 1); refreshTexts(); } };
    nextBtn.onClick  = [this] { proc.setMission ((proc.getMission() + 1) % (int) bm::missions().size()); refreshTexts(); };
    langBtn.onClick  = [this] { proc.setJapanese (! proc.isJapanese()); refreshTexts(); };
    for (int i = 0; i < 3; ++i) levelBtn[i].onClick = [this, i] { proc.setLevel (i); refreshTexts(); };
    revealBtn.setClickingTogglesState (true);
    revealBtn.onClick = [this] { proc.revealed = revealBtn.getToggleState(); refreshTexts(); };
    hintBtn.onClick = [this] { proc.openHint(); refreshTexts(); };
    judgeBtn.setToggleState (true, juce::dontSendNotification); judgeBtn.onClick = [this] { judge(); };
    liveBtn.setClickingTogglesState (true);
    liveBtn.onClick = [this] { proc.setLiveScore (liveBtn.getToggleState()); refreshTexts(); };
    modeMyBtn.onClick = [this] { proc.setMode (jpk::lab::Mode::MyMix); applyMode(); };
    modeLessonBtn.onClick = [this] { proc.setMode (jpk::lab::Mode::Lessons); applyMode(); };
    compareBtn.onStateChange = [this] { proc.compareHeld = compareBtn.isDown(); };
    roleBtn.onClick = [this]
    {
        juce::PopupMenu m;
        for (int i = 0; i < jpk::lab::kNumRoles; ++i) m.addItem (i + 1, u8 (jpk::lab::roleName (i, false)), true, i == proc.getRole());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&roleBtn), [this] (int r) { if (r > 0) { proc.setRole (r - 1); refreshTexts(); } });
    };
    songBtn.onClick = [this]
    {
        juce::PopupMenu m;
        for (int s = 0; s < StemSynth::kNumVariations; ++s) m.addItem (s + 1, StemSynth::variationName (s, false), true, s == proc.getStyle());
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&songBtn), [this] (int r) { if (r > 0) { proc.setStyle (r - 1); refreshTexts(); } });
    };
    stopBtn.onClick = [this] { if (! proc.isTrackSource()) proc.setPlaying (! proc.isPlaying()); };
    demoBtn.onClick = [this] { proc.setTrackSource (false); refreshTexts(); };
    trackBtn.onClick = [this] { proc.setTrackSource (true); refreshTexts(); };
    bypassBtn.setClickingTogglesState (true);
    bypassAtt = std::make_unique<BA> (proc.apvts, pid::bypass, bypassBtn);
    matchBtn.setTracking (0.04f); songBtn.setTracking (0.02f);
    matchBtn.onClick = [this] { if (auto* pr = proc.apvts.getParameter (pid::matchLvl)) pr->setValueNotifyingHost (pr->getValue() > 0.5f ? 0.0f : 1.0f); };
    bypassBtn.setTracking (0.05f);
    compareBtn.setTracking (0.05f);

    const char* ids[8] { pid::thr, pid::ratio, pid::attack, pid::release, pid::makeup, pid::eqLow, pid::eqMid, pid::eqHigh };
    const AK::Size sizes[8] { AK::Size::Large, AK::Size::Large, AK::Size::Medium, AK::Size::Medium, AK::Size::Small, AK::Size::Small, AK::Size::Small, AK::Size::Small };
    const char* names[8] { "THRESHOLD", "RATIO", "ATTACK", "RELEASE", "MAKEUP", "LOW 80 Hz", "MID 300 Hz", "HIGH 8 kHz" };
    const char* units[8] { "dB", ":1", "ms", "ms", "dB", "", "", "" };
    const double defs[8] { 0.0, 1.0, 10.0, 150.0, 0.0, 0.0, 0.0, 0.0 };
    for (size_t i = 0; i < 8; ++i)
    {
        knobs[i] = std::make_unique<AK> (sizes[i]);
        knobs[i]->setCaption (names[i], units[i]);
        knobs[i]->setBipolar (i >= 5);
        knobs[i]->setDoubleClickReturnValue (true, defs[i]);
        addAndMakeVisible (*knobs[i]);
        knobAtt[i] = std::make_unique<SA> (proc.apvts, ids[i], *knobs[i]);
    }
    lastHash = toolsHash();
    setupHelp();
    help.toFront (false);
    refreshTexts();
    startTimerHz (30);
}

BusView::~BusView() { proc.compareHeld = false; stopTimer(); setLookAndFeel (nullptr); }

void BusView::refreshPicker()
{
    std::vector<LessonPicker::Item> items;
    for (size_t i = 0; i < bm::missions().size(); ++i)
        items.push_back ({ bm::missions()[i].code, bm::shortName ((int) i), proc.getProgress().isPassed (bm::missions()[i].code) });
    picker.set (std::move (items), proc.getMission());
}

void BusView::refreshTexts()
{
    const bool j = ja();
    refreshPicker();
    for (int i = 0; i < 3; ++i) levelBtn[i].setToggleState (i == proc.getLevel(), juce::dontSendNotification);
    prevBtn.setEnabled (proc.getMission() > 0);
    revealBtn.setToggleState (proc.revealed, juce::dontSendNotification);
    langBtn.setButtonText (j ? "JA" : "EN");
    hintBtn.setButtonText ("HINT " + juce::String (proc.hints.opened) + " / 3");
    hintBtn.setEnabled (proc.hints.canOpenMore());
    liveBtn.setToggleState (proc.isLiveScore(), juce::dontSendNotification);
    roleBtn.setButtonText (u8 (jpk::lab::roleName (proc.getRole(), false)));
    applyMode();
    resized();
    repaint();
}

void BusView::applyMode()
{
    const bool mm = proc.isMyMix();
    lastMode = mm ? 0 : 1;
    modeMyBtn.setToggleState (mm, juce::dontSendNotification);
    modeLessonBtn.setToggleState (! mm, juce::dontSendNotification);
    for (auto* c : std::initializer_list<juce::Component*> { &prevBtn, &picker, &nextBtn, &levelBtn[0], &levelBtn[1], &levelBtn[2], &retryBtn, &revealBtn, &judgeBtn, &liveBtn, &hintBtn, &stopBtn, &demoBtn, &trackBtn, &songBtn })
        c->setVisible (! mm);
    judgeBtn.setVisible (! mm);
    compareBtn.setVisible (mm); roleBtn.setVisible (mm);
    const char* ids[8] { pid::thr, pid::ratio, pid::attack, pid::release, pid::makeup, pid::eqLow, pid::eqMid, pid::eqHigh };
    for (size_t i = 0; i < 8; ++i) knobs[i]->setEnabled (proc.toolFree (ids[i]));
    resized(); repaint();
}

void BusView::judge()
{
    const double now = juce::Time::getMillisecondCounterHiRes(), ready = proc.lastToolChange + 6500.0;   // the 6 s measuring window must settle
    if (now < ready) { proc.judgePendingAt = ready; repaint(); return; }
    proc.judge();
    repaint();
}

float BusView::toolsHash() const
{
    float h = 0.0f, k = 1.0f;
    for (auto* id : { pid::thr, pid::ratio, pid::knee, pid::attack, pid::release, pid::makeup, pid::bypass, pid::eqLow, pid::eqMid, pid::eqHigh }) { h += k * proc.apvts.getRawParameterValue (id)->load(); k *= 1.37f; }
    return h;
}

void BusView::timerCallback()
{
    if (lastMode != (proc.isMyMix() ? 0 : 1) || proc.getMission() != lastMission) { lastMission = proc.getMission(); refreshTexts(); }
    if (proc.isMyMix()) guide = proc.guideItems();
    reading = proc.reading(); onsets = proc.onsetReading();
    score = proc.currentScore();
    const double now = juce::Time::getMillisecondCounterHiRes();
    const float h = toolsHash();
    if (h != lastHash) { lastHash = h; proc.lastToolChange = now; if (proc.hasJudged) proc.judgedStale = true; }
    if (proc.judgePendingAt > 0.0 && now >= proc.judgePendingAt) judge();
    if (! proc.isMyMix() && proc.isLiveScore() && score.valid && score.passed && ! proc.getProgress().isPassed (proc.mission().code))
    { proc.getProgress().markPassed (proc.mission().code); refreshPicker(); }
    judgeBtn.setEnabled (proc.judgePendingAt <= 0.0);
    matchBtn.setToggleState (proc.apvts.getRawParameterValue (pid::matchLvl)->load() > 0.5f, juce::dontSendNotification);
    // SOURCE: the selected source is the white (hot) one; STOP / PLAY is for the demo only
    const bool tr_ = proc.isTrackSource(), pl = proc.isPlaying();
    demoBtn.setSkin (tr_ ? FB::Skin::Panel : FB::Skin::Hot); trackBtn.setSkin (tr_ ? FB::Skin::Hot : FB::Skin::Panel);
    demoBtn.setToggleState (! tr_, juce::dontSendNotification); trackBtn.setToggleState (tr_, juce::dontSendNotification);
    stopBtn.setIcon (pl ? FB::Icon::Stop : FB::Icon::Play); stopBtn.setSmallCaption (pl ? "STOP" : "PLAY"); stopBtn.setEnabled (! tr_);
    {
        auto nm = juce::String (StemSynth::variationName (proc.getStyle(), false)).fromFirstOccurrenceOf (". ", false, false).replace (" (", u8 (" \xc2\xb7 ")).replace (")", "");
        songBtn.setButtonText (tr_ ? juce::String ("DAW TRACK INPUT") : (pl ? u8 ("\xe2\x96\xb6 ") : juce::String()) + nm);
        songBtn.setEnabled (! tr_);
    }
    vuShown = (vuSrc == 0 ? proc.vuInDb() : proc.vuDb()) + 18.0f;
    vuGr += (proc.grNowDb() - vuGr) * 0.35f;
    trace.update();
    repaint (cardArea); repaint (vuArea); repaint (readoutArea); repaint (judgeArea); curve.repaint();
}

//==============================================================================
void BusView::paint (juce::Graphics& g)
{
    g.fillAll (col::bg);
    drawTopBar (g, barArea);
    {   // brand
        auto b = barArea.reduced (12, 0).withWidth (224);
        g.setColour (col::text); g.setFont (caps (14.0f, 0.08f));
        g.drawText ("MSN090 BUS", b.removeFromTop (barArea.getHeight() / 2 + 4).withTrimmedTop (4), juce::Justification::bottomLeft, false);
        g.setColour (col::sub); g.setFont (sans (11.0f));
        g.drawText (u8 ("Mix Study Note \xc2\xb7 Bus \xc2\xb7 v" JucePlugin_VersionString), b, juce::Justification::topLeft, false);
    }
    for (int i = 0; i < 4; ++i) if (sepX[i] > 0) drawBarSeparator (g, sepX[i], barArea);
    drawPanel (g, cardArea);
    if (proc.isMyMix()) paintLeftMyMix (g); else paintLeftLesson (g);
    paintVU (g); paintReadout (g);
    if (proc.isMyMix()) paintGuide (g); else paintJudge (g);
    paintDialsPanel (g);
}

juce::String BusView::criteriaName (const juce::String& s) const
{
    juce::String out; int depth = 0;
    for (auto it = s.getCharPointer(); ! it.isEmpty(); ++it)
    {
        const auto c = *it;
        if (c == 0xFF08 || c == '(') { ++depth; continue; }
        if (c == 0xFF09 || c == ')') { depth = juce::jmax (0, depth - 1); continue; }
        if (depth == 0) out += juce::String::charToString (c);
    }
    return out.trim();
}

void BusView::paintLeftLesson (juce::Graphics& g)
{
    const auto& m = proc.mission();
    const bool j = ja();
    g.setColour (col::target); g.setFont (mono (13.0f, true));
    g.drawText (juce::String (m.code) + u8 (" \xc2\xb7 ") + levelShort (proc.getLevel()), codeR, juce::Justification::centredLeft, false);
    drawLines (g, m.title.get (j), titleR, sans (18.0f, true), col::text, 2, 1.4f);
    drawCaps (g, "MISSION", missionLabelR);
    const auto& st = bm::stepsAt (proc.getMission());
    for (int i = 0; i < 4; ++i)
    {
        auto row = stepR[i];
        const auto chip = row.removeFromLeft (dim::chip).removeFromTop (dim::chip).translated (0, 0);
        g.setColour (col::hotBg); g.fillRect (chip);
        g.setColour (col::hotFg); g.setFont (mono (12.0f, true)); g.drawText (juce::String (i + 1), chip, juce::Justification::centred, false);
        row.removeFromLeft (10);
        drawLines (g, st.s[(size_t) i].get (j).replace ("**", ""), row.withTrimmedTop (0), sans (15.0f), col::text, 2, 1.2f);
    }
    {   // PASS CRITERIA: amber rule at the left, name over mono numbers
        g.setColour (col::target); g.fillRect (critR.getX(), critR.getY(), 3, critR.getHeight());
        auto c = critR.withTrimmedLeft (13);
        drawCaps (g, "PASS CRITERIA", c.removeFromTop (18), col::target);
        const float s = jpk::lab::toleranceScale (proc.getLevel());
        for (const auto& gl : m.goals)
        {
            auto row = c.removeFromTop (34);
            g.setColour (col::target); g.setFont (sans (13.0f));   // item name = amber, number = white
            g.drawFittedText (criteriaName (gl.name.get (j)), row.removeFromTop (17), juce::Justification::centredLeft, 1, 0.9f);
            g.setColour (col::text); g.setFont (mono (13.0f));
            g.drawText (num (gl.ref, gl.decimals) + u8 (" \xc2\xb1 ") + num (gl.tol * s, gl.decimals) + (gl.unit[0] ? juce::String (" ") + gl.unit : juce::String()), row, juce::Justification::centredLeft, false);
        }
    }
    drawCaps (g, "SOURCE", sourceLabelR);
    {   // AUTO checkbox
        auto a = autoR; auto box = a.removeFromLeft (14).withSizeKeepingCentre (11, 11).toFloat();
        if (proc.isAutoSource()) { g.setColour (col::text); g.fillRect (box); } else { g.setColour (col::sub); g.drawRect (box, 1.0f); }
        g.setColour (col::sub); g.setFont (sans (11.0f));
        g.drawText (u8 ("AUTO \xc2\xb7 DAW PLAY \xe2\x86\x92 TRACK") , a.withTrimmedLeft (6), juce::Justification::centredLeft, false);
    }
    drawCaps (g, "LISTEN", listenLabelR);
    if (proc.hints.opened > 0)
    {
        const int n = juce::jmin (proc.hints.opened, 3);
        auto r = hintTextR;
        drawCaps (g, "HINT " + juce::String (n), r.removeFromTop (14), col::target);
        g.setColour (col::text); g.setFont (sans (12.0f));
        g.drawFittedText (m.hints[(size_t) (n - 1)].get (j), r, juce::Justification::topLeft, 3, 0.95f);
    }
    {
        const int total = (int) bm::missions().size();
        int passed = 0;
        for (int i = 0; i < total; ++i) if (proc.getProgress().isPassed (bm::missions()[(size_t) i].code)) ++passed;
        g.setColour (col::ring); g.fillRect (progBarR);
        g.setColour (col::sub); g.fillRect (progBarR.withWidth (progBarR.getWidth() * passed / juce::jmax (1, total)));
        g.setFont (sans (11.0f)); g.drawText ("COURSE " + juce::String (passed) + " / " + juce::String (total), progLabelR, juce::Justification::centredLeft, false);
    }
}

void BusView::paintLeftMyMix (juce::Graphics& g)
{
    const bool j = ja();
    g.setColour (col::target); g.setFont (mono (13.0f, true)); g.drawText ("MY MIX", codeR, juce::Justification::centredLeft, false);
    drawLines (g, tr ("自分の曲のバス処理", "Bus processing on your track"), titleR, sans (18.0f, true), col::text, 2, 1.4f);
    g.setColour (col::text.withAlpha (0.9f)); g.setFont (sans (13.0f));
    g.drawFittedText (tr ("DAW の入力にそのままかかります。点数や判定はありません。Ratio 1:1 は何もしません。Threshold と Ratio から整え、ランプとメーターで確認します。",
                          "Runs on the DAW input as a real processor. No score, no judging. Ratio 1:1 does nothing. Set Threshold and Ratio first, then check the lamps and meters."),
                      descR, juce::Justification::topLeft, 6, 0.95f);
    drawCaps (g, "TRACK ROLE", roleLabelR);
    drawCaps (g, "CHECKPOINTS", checkR.withHeight (14));
    auto r = checkR.withTrimmedTop (22);
    for (const auto& it : guide)
    {
        auto row = r.removeFromTop (28);
        if (row.getHeight() < 28) break;
        const auto dot = row.removeFromLeft (20).toFloat();
        drawDot (g, dot.getCentreX(), dot.getCentreY(), 10.0f, jpk::lab::lampColour (it.lamp));
        auto vr = row.removeFromRight (84);
        g.setColour (col::text); g.setFont (sans (13.0f)); g.drawText (it.name.get (j), row, juce::Justification::centredLeft, false);
        g.setColour (col::sub); g.setFont (mono (12.0f)); g.drawText (it.value.isEmpty() ? u8 ("\xe2\x80\x94") : it.value, vr, juce::Justification::centredRight, false);
    }
    drawCaps (g, "LISTEN", listenLabelR);
}

void BusView::paintDialsPanel (juce::Graphics& g)
{
    drawPanel (g, dialsArea);
    const int cx0 = knobs[0]->getX(), cx1 = knobs[4]->getRight(), ex0 = knobs[5]->getX();
    drawCaps (g, "BUS COMPRESSOR", { cx0, dialsArea.getY() + 16, cx1 - cx0, 14 });
    drawCaps (g, "BUS EQ (1 TO 2 dB)", { ex0, dialsArea.getY() + 16, 264, 14 });
    g.setColour (col::selected.withAlpha (0.6f)); g.fillRect ((cx1 + ex0) / 2, dialsArea.getY() + 16, 1, dialsArea.getHeight() - 32);
}

void BusView::paintVU (juce::Graphics& g)
{
    drawPanel (g, vuArea);
    drawCaps (g, "VU METER", { vuArea.getX() + 16, vuArea.getY() + 16, 100, 14 });
    VUSpec s;
    auto frac = [] (double db) { return (float) (100.0 * std::pow (10.0, db / 20.0) / 141.25); };
    if (vuSrc == 2)
    {
        for (int d : { 0, 2, 4, 6, 8, 10, 12, 16, 20 }) s.ticks.push_back ({ 1.0f - (float) d / 20.0f, juce::String (d), false });
        s.needle = 1.0f - juce::jlimit (0.0f, 20.0f, vuGr) / 20.0f;
        s.valueText = (vuGr < 0.05f ? juce::String ("0.0") : kMinus + juce::String (vuGr, 1)) + " dB";
    }
    else
    {
        for (int d : { -20, -10, -5, 0, 3 }) s.ticks.push_back ({ frac (d), d > 0 ? "+" + juce::String (d) : (d == 0 ? juce::String ("0") : kMinus + juce::String (-d)), d >= 0 });
        s.hotFrom = frac (0.0); s.hotTo = 1.0f;
        s.needle = juce::jlimit (0.0f, 1.0f, frac ((double) vuShown));
        s.valueText = vuShown > -40.0f ? signedNum (vuShown, 1) + " VU" : u8 ("\xe2\x80\x94");
    }
    drawFlatVU (g, juce::Rectangle<int> (vuArea.getX() + 16, vuArea.getY() + 48, vuArea.getWidth() - 32, vuArea.getHeight() - 56), s);
}

void BusView::paintReadout (juce::Graphics& g)
{
    drawPanel (g, readoutArea);
    drawCaps (g, "READOUT", { readoutArea.getX() + 16, readoutArea.getY() + 16, 100, 14 });
    helpCells.clear();
    const bool ok = reading.valid;
    const auto dash = u8 ("\xe2\x80\x94");
    auto cell = [&] (int col_, int row, const juce::String& label, const juce::String& value)
    {
        if (label.isEmpty()) return;
        juce::Rectangle<int> c (readoutArea.getX() + 16 + col_ * 124, readoutArea.getY() + 48 + row * 44, 124, 40);
        helpCells.push_back ({ c, label });
        g.setColour (col::sub); g.setFont (sans (11.0f)); g.drawText (label, c.removeFromTop (15), juce::Justification::centredLeft, false);
        g.setColour (col::text); g.setFont (mono (22.0f)); g.drawText (value, c, juce::Justification::centredLeft, false);
    };
    cell (0, 0, "GR peak", ok ? juce::String (reading.grPk, 1) + " dB" : dash);
    cell (1, 0, "Active time", ok ? num (reading.activePct, 0) + " %" : dash);
    cell (0, 1, "Range shrink", ok ? juce::String (reading.rangeShrink(), 1) + " dB" : dash);
    if (! proc.isMyMix())
    {
        const bool lv = proc.levelDiffValid() && ! proc.apvts.getRawParameterValue (pid::bypass)->load();
        const bool d = proc.mission().drumsOnly;
        cell (1, 1, "Level diff", lv ? signedNum (proc.levelDiffDb(), 1) + " dB" : dash);
        if (d) { cell (0, 2, "Head", onsets.valid ? juce::String (onsets.headThrough, 2) : dash); cell (1, 2, "Recovery", onsets.valid ? juce::String (onsets.recoveryDb, 2) + " dB" : dash); }
    }
}

juce::String BusView::helpTextFor (const juce::String& k) const
{
    if (k == "GR peak")      return tr ("直近6秒で一番大きかったゲインリダクション（dB）。大きいほど強くかかっています。", "Largest gain reduction in the last 6 s (dB). Bigger = stronger compression.");
    if (k == "Active time")  return tr ("6秒のうち、コンプが動いていた時間の割合。100%近いと常に潰しています。", "Share of the last 6 s in which the compressor was working. Near 100 % = squashing all the time.");
    if (k == "Range shrink") return tr ("音量の大小差（大きい所−小さい所）が、入力から出力でどれだけ縮んだか（dB）。大きいほどダイナミクスが小さくなっています。", "How much the loud-to-quiet spread shrank from input to output (dB). Bigger = less dynamics.");
    if (k == "Level diff")   return tr ("処理後−処理前の平均音量差（dB）。ズレると「大きい方が良く聞こえる」錯覚が出ます。", "Average output minus input level (dB). A mismatch makes the louder one sound better.");
    if (k == "Head")         return tr ("ドラムの頭（立ち上がり）がどれだけ通ったか。小さいほどよく通っています。", "How much of the drum's attack got through. Smaller = more punch kept.");
    if (k == "Recovery")     return tr ("次の拍までにゲインが戻りきれず残った量（dB）。0に近いほど戻っています。", "Gain reduction still left when the next beat arrives (dB). Near 0 = fully recovered.");
    return {};
}

void BusView::mouseMove (const juce::MouseEvent& e)
{
    const auto p = e.getEventRelativeTo (this).getPosition();
    if (! proc.isMyMix() && autoR.contains (p))
    {
        help.showAt (autoR, "AUTO", tr ("オンにすると、DAW が再生を始めたときデモを自動で止めて TRACK に切り替えます。", "On: when the DAW starts playing, the demo stops and the input switches to TRACK."));
        return;
    }
    for (const auto& hc : helpCells)
        if (hc.first.contains (p)) { help.showAt (hc.first, hc.second, helpTextFor (hc.second)); return; }
    help.hide();
}
void BusView::mouseExit (const juce::MouseEvent&) { help.hide(); }
void BusView::mouseDown (const juce::MouseEvent& e)
{
    if (! proc.isMyMix() && autoR.contains (e.getPosition())) { proc.setAutoSource (! proc.isAutoSource()); repaint (autoR); }
}

void BusView::setupHelp()
{
    help.isOn = [this] { return helpOn; };
    help.isJa = [this] { return ja(); };
    jpk::flat::CommonControls c;
    c.curve = &curveBtn; c.help = &helpBtn; c.live = &liveBtn; c.stop = &stopBtn; c.demo = &demoBtn; c.track = &trackBtn; c.bypass = &bypassBtn; c.match = &matchBtn;
    c.judge = &judgeBtn; c.answer = &revealBtn; c.retry = &retryBtn; c.lang = &langBtn; c.lesson = &modeLessonBtn; c.myMix = &modeMyBtn; c.prev = &prevBtn; c.next = &nextBtn;
    c.vuIn = &vuBtn[0]; c.vuOut = &vuBtn[1]; c.vuGr = &vuBtn[2]; c.hint = &hintBtn; c.compare = &compareBtn; c.role = &roleBtn; c.song = &songBtn; c.picker = &picker; c.zoom = &zoom;
    for (int i = 0; i < 3; ++i) c.level[i] = &levelBtn[i];
    c.stopTitle = [this] { return proc.isPlaying() ? juce::String ("STOP") : juce::String ("PLAY"); };
    c.hintTitle = [this] { return "HINT " + juce::String (proc.hints.opened) + " / 3"; };
    c.langTitle = [this] { return ja() ? juce::String ("JA") : juce::String ("EN"); };
    attachCommonHelp (help, c);
    const char* names[8] { "THRESHOLD", "RATIO", "ATTACK", "RELEASE", "MAKEUP", "LOW 80 Hz", "MID 300 Hz", "HIGH 8 kHz" };
    const char* ja_[8] {
        "圧縮を始める音量。これより大きい音だけが下げられます。低いほど多くの音にかかります。",
        "しきい値を超えた分を何分の1にするか。大きいほど強く抑えます。1:1 は何もしません。",
        "圧縮がかかり始めるまでの速さ。遅いと頭（アタック）が通り、速いと頭も抑えます。",
        "圧縮が戻るまでの速さ。速いと息継ぎ感、遅いと音が潰れたままになります。",
        "圧縮で下がった音量を持ち上げます。聴き比べるときは音量をそろえます。",
        "80 Hz 付近のバス EQ。±1〜2 dB の小さな補正でまとまりを整えます。",
        "300 Hz 付近のバス EQ。こもりや濁りを小さく整えます。",
        "8 kHz 付近のバス EQ。空気感や明るさを小さく整えます。" };
    const char* en_[8] {
        "The level where compression starts. Only louder sound is pulled down; lower = more of the signal is hit.",
        "How strongly the part above Threshold is reduced. Higher = harder. 1:1 does nothing.",
        "How fast compression takes hold. Slow lets the attack through, fast clamps it too.",
        "How fast compression lets go. Fast can pump, slow can stay squashed.",
        "Lifts the level lost to compression. Match the loudness when you compare.",
        "Bus EQ around 80 Hz. Small moves of 1 to 2 dB glue the low end.",
        "Bus EQ around 300 Hz. A small trim for boxiness and mud.",
        "Bus EQ around 8 kHz. A small trim for air and brightness." };
    for (size_t i = 0; i < 8; ++i) help.attach (*knobs[i], juce::String (names[i]), u8 (ja_[i]), u8 (en_[i]));
}

void BusView::paintGuide (juce::Graphics& g)
{
    drawPanel (g, judgeArea);
    drawCaps (g, "GUIDE", { judgeArea.getX() + 16, judgeArea.getY() + 16, 100, 14 });
    auto r = judgeArea.reduced (16, 0).withTrimmedTop (48).withTrimmedBottom (16);
    g.setColour (col::sub); g.setFont (sans (12.0f));
    g.drawFittedText (tr ("目安です。点数ではありません。", "A rule of thumb, not a score."), r.removeFromTop (18), juce::Justification::topLeft, 1);
    r.removeFromTop (8);
    bool any = false;
    for (const auto& it : guide)
    {
        if (it.lamp != jpk::lab::Lamp::Yellow && it.lamp != jpk::lab::Lamp::Red) continue;
        any = true;
        auto row = r.removeFromTop (62);
        const auto dot = row.removeFromLeft (22).removeFromTop (22).toFloat();
        drawDot (g, dot.getCentreX(), dot.getCentreY(), 10.0f, jpk::lab::lampColour (it.lamp));
        g.setColour (col::text); g.setFont (sans (13.0f, true));
        g.drawText (it.name.get (ja()) + "  " + it.value, row.removeFromTop (20), juce::Justification::centredLeft, false);
        g.setColour (col::sub); g.setFont (sans (12.0f));
        g.drawFittedText (it.reason.get (ja()), row, juce::Justification::topLeft, 2);
    }
    if (! any)
    {
        g.setColour (reading.valid ? col::text : col::sub); g.setFont (sans (14.0f));
        g.drawFittedText (reading.valid ? tr ("気になる点はありません。", "Nothing stands out.") : tr ("再生すると表示されます（約0.2秒〜）。", "Play to see the guide."), r.removeFromTop (44), juce::Justification::topLeft, 2);
    }
}

void BusView::paintJudge (juce::Graphics& g)
{
    drawPanel (g, judgeArea);
    drawCaps (g, "JUDGE", { judgeArea.getX() + 16, judgeArea.getY() + 16, 100, 14 });
    auto r = judgeArea.reduced (16, 0).withTrimmedTop (48).withTrimmedBottom (16 + dim::btnH + 12);
    const bool live = proc.isLiveScore();
    auto note = [&] (const juce::String& t, juce::Colour c = col::text) { g.setColour (c); g.setFont (sans (15.0f)); g.drawFittedText (t, r, juce::Justification::topLeft, 6, 0.95f); };
    if (! live && proc.judgePendingAt > 0.0) { note (tr ("判定中…（数字が落ち着くまで数秒お待ちください）", "Judging... (a few seconds while the numbers settle)"), col::target); return; }
    if (! score.valid)
    {
        note (proc.isTrackSource() ? tr ("DAW を再生すると判定できます。Bypass 中は音量差は測れません。", "Play the DAW to judge. The level difference is not measured while Bypass is on.")
              : (proc.isPlaying() ? tr ("数字が出るまで少しお待ちください（最大 6 秒）。Bypass 中は音量差は測れません。", "Wait for the numbers (up to 6 s). The level difference is not measured while Bypass is on.")
                                  : tr ("PLAY を押すと判定できます。", "Press PLAY: judging needs sound.")), col::sub);
        return;
    }
    if (! live && ! proc.hasJudged) { note (tr ("耳とメーターで設定できたら［JUDGE］を押します。", "Set it by ear and meter, then press [JUDGE].")); return; }
    const auto& sc = shownScore();
    if (! live && proc.judgedStale)
    {
        g.setColour (col::target); g.setFont (sans (12.0f));
        g.drawFittedText (tr ("設定を変えました。もう一度［JUDGE］を押してください（下は前回）。", "Settings changed. Press JUDGE again (below: the last one)."), r.removeFromTop (34), juce::Justification::topLeft, 2);
    }
    g.setColour (sc.passed ? col::text : col::target); g.setFont (mono (26.0f, true));
    g.drawText ((sc.passed ? u8 ("\xe2\x9c\x93 PASS ") : juce::String ("RETRY ")) + juce::String (juce::roundToInt (sc.score)) + " / 100", r.removeFromTop (34), juce::Justification::centredLeft, false);
    const int rowH = proc.revealed ? 34 : 44;
    for (const auto& it : sc.items)
    {
        auto row = r.removeFromTop (rowH);
        g.setColour (col::text); g.setFont (sans (12.0f));
        g.drawFittedText (criteriaName (it.name.get (ja())), row.removeFromTop (16), juce::Justification::centredLeft, 1, 0.9f);
        auto bar = row.removeFromTop (8).toFloat();
        g.setColour (col::ring); g.fillRect (bar);
        const float cx = bar.getCentreX(), half = bar.getWidth() * 0.5f;
        const float e = juce::jlimit (-2.5f, 2.5f, it.error() / it.tolerance);
        g.setColour (it.ok() ? col::data : col::target);
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (std::min (cx, cx + e / 2.5f * half), bar.getY(), std::max (cx, cx + e / 2.5f * half) + 1.0f, bar.getBottom()));
        g.setColour (col::target);
        g.fillRect (cx - half / 2.5f, bar.getY() - 2.0f, 1.0f, bar.getHeight() + 4.0f); g.fillRect (cx + half / 2.5f, bar.getY() - 2.0f, 1.0f, bar.getHeight() + 4.0f);
        g.setColour (col::text); g.fillRect (cx - 0.5f, bar.getY() - 3.0f, 1.0f, bar.getHeight() + 6.0f);
        if (! proc.revealed)
        {
            const int dec = it.unit.isEmpty() ? 1 : 2;
            g.setColour (col::sub); g.setFont (mono (11.0f));
            g.drawText (juce::String ("TARGET ") + juce::String (it.reference, dec) + "  YOURS " + juce::String (it.yours, dec) + u8 ("  TOL \xc2\xb1") + juce::String (it.tolerance, dec), row, juce::Justification::centredLeft, false);
        }
    }
    r.removeFromTop (6);
    if (proc.revealed)
    {
        g.setColour (col::sub); g.setFont (sans (12.0f));
        g.drawFittedText (bm::answerAt (proc.getMission()).get (ja()) + tr ("\n結果が合えば、別の設定でも正解です。", "\nAny other setting that reaches the result also passes."), r, juce::Justification::topLeft, 4, 0.95f);
    }
    else if (sc.passed) { g.setColour (col::text); g.setFont (sans (12.0f)); g.drawFittedText (tr ("合格！ 次のレッスンへ進めます。", "Passed! You can go on to the next lesson."), r, juce::Justification::topLeft, 2); }
}

//==============================================================================
void BusView::resized()
{
    const int W = getWidth(), H = getHeight();
    barArea = { dim::outerX, dim::outerTop, W - 2 * dim::outerX, dim::barH };
    const int top = barArea.getBottom() + dim::panelGap, bottom = H - 24;
    cardArea = { dim::outerX, top, dim::leftW, bottom - top };
    const int rx = W - dim::outerX - dim::rightW;
    vuArea = { rx, top, dim::rightW, 220 };
    readoutArea = { rx, vuArea.getBottom() + dim::panelGap, dim::rightW, 184 };
    judgeArea = { rx, readoutArea.getBottom() + dim::panelGap, dim::rightW, bottom - (readoutArea.getBottom() + dim::panelGap) };
    const int cx = cardArea.getRight() + dim::panelGap, cw = rx - dim::panelGap - cx;
    trace.setBounds (cx, top, cw, 330);
    curve.setBounds (cx, top + 330 + dim::panelGap, cw, 150);
    dialsArea = { cx, top + 330 + dim::panelGap + 150 + dim::panelGap, cw, bottom - (top + 330 + dim::panelGap + 150 + dim::panelGap) };
    credit.setBounds (W - dim::outerX - 240, H - 22, 240, 16);
    help.setBounds (getLocalBounds()); help.toFront (false);

    // ---- top bar
    for (auto& s : sepX) s = 0;
    {
        const bool mm = proc.isMyMix();
        auto h = barArea.reduced (12, 6);
        h.removeFromLeft (224); sepX[0] = h.getX(); h.removeFromLeft (13);
        modeLessonBtn.setBounds (h.removeFromLeft (84)); h.removeFromLeft (dim::btnGap); modeMyBtn.setBounds (h.removeFromLeft (84));
        langBtn.setBounds (h.removeFromRight (44)); h.removeFromRight (dim::btnGap);
        zoom.setBounds (h.removeFromRight (62)); h.removeFromRight (dim::btnGap);
        if (! mm) { retryBtn.setBounds (h.removeFromRight (96)); h.removeFromRight (dim::groupGap); }
        else h.removeFromRight (dim::groupGap);
        sepX[3] = h.getRight() + 6;
        if (! mm)
        {
            h.removeFromLeft (dim::groupGap); sepX[1] = h.getX(); h.removeFromLeft (13);
            prevBtn.setBounds (h.removeFromLeft (32)); h.removeFromLeft (dim::btnGap);
            picker.setBounds (h.removeFromLeft (340)); h.removeFromLeft (dim::btnGap);
            nextBtn.setBounds (h.removeFromLeft (32));
            h.removeFromLeft (dim::groupGap); sepX[2] = h.getX(); h.removeFromLeft (13);
            for (int i = 0; i < 3; ++i) { levelBtn[i].setBounds (h.removeFromLeft (52)); h.removeFromLeft (dim::btnGap); }
        }
    }

    // ---- dials
    {
        const int slot[8] { 104, 104, 84, 84, 88, 80, 80, 80 };
        int x = dialsArea.getX() + 16 + (dialsArea.getWidth() - 32 - 736) / 2;
        const int y = dialsArea.getY() + 44;
        for (size_t i = 0; i < 8; ++i)
        {
            if (i == 5) x += 24;
            knobs[i]->setBounds (x, y, slot[i], AK::kHeight); x += slot[i];
        }
    }
    // ---- right panels
    for (int k = 0; k < 3; ++k) vuBtn[k].setBounds (vuArea.getRight() - 16 - 3 * 46 + k * 46, vuArea.getY() + 11, 44, 24);
    helpBtn.setBounds (readoutArea.getRight() - 16 - 72, readoutArea.getY() + 11, 72, 24);
    curveBtn.setBounds (trace.getRight() - 16 - 88, trace.getY() + 11, 88, 24);
    liveBtn.setBounds (judgeArea.getRight() - 16 - 120, judgeArea.getY() + 11, 120, 24);
    {
        auto row = juce::Rectangle<int> (judgeArea.getX() + 16, judgeArea.getBottom() - 16 - dim::btnH, judgeArea.getWidth() - 32, dim::btnH);
        const int hw = (row.getWidth() - dim::btnGap) / 2;
        judgeBtn.setBounds (row.removeFromLeft (hw)); row.removeFromLeft (dim::btnGap); revealBtn.setBounds (row);
    }

    // ---- left card
    auto r = cardArea.reduced (dim::panelPad);
    for (auto* rr : { &codeR, &titleR, &missionLabelR, &critR, &sourceLabelR, &autoR, &listenLabelR, &hintTextR, &progLabelR, &progBarR, &roleLabelR, &checkR, &descR }) *rr = {};
    if (proc.isMyMix())
    {
        compareBtn.setBounds (r.removeFromBottom (dim::btnH)); r.removeFromBottom (dim::btnGap);
        auto lm = r.removeFromBottom (dim::btnH);
        const int hw = (lm.getWidth() - dim::btnGap) / 2;
        bypassBtn.setBounds (lm.removeFromLeft (hw)); lm.removeFromLeft (dim::btnGap); matchBtn.setBounds (lm);
        r.removeFromBottom (8); listenLabelR = r.removeFromBottom (14); r.removeFromBottom (16);
        codeR = r.removeFromTop (16); r.removeFromTop (4); titleR = r.removeFromTop (52); r.removeFromTop (4);
        descR = r.removeFromTop (130); r.removeFromTop (12);
        roleLabelR = r.removeFromTop (14); r.removeFromTop (8); roleBtn.setBounds (r.removeFromTop (dim::btnH)); r.removeFromTop (16);
        checkR = r;
    }
    else
    {
        codeR = r.removeFromTop (16); r.removeFromTop (4);
        titleR = r.removeFromTop (52); r.removeFromTop (10);
        missionLabelR = r.removeFromTop (14); r.removeFromTop (6);
        for (auto& s : stepR) s = r.removeFromTop (42);
        r.removeFromTop (10);
        critR = r.removeFromTop (18 + 34 * (int) proc.mission().goals.size() + 6); r.removeFromTop (16);
        sourceLabelR = r.removeFromTop (14); r.removeFromTop (8);
        {
            auto src = r.removeFromTop (dim::hotBox);
            stopBtn.setBounds (src.removeFromLeft (dim::hotBox)); src.removeFromLeft (8);
            auto seg = src.removeFromTop (28);
            const int hw = (seg.getWidth() - dim::btnGap) / 2;
            demoBtn.setBounds (seg.removeFromLeft (hw)); seg.removeFromLeft (dim::btnGap); trackBtn.setBounds (seg);
            src.removeFromTop (dim::btnGap); songBtn.setBounds (src.removeFromTop (22));
        }
        r.removeFromTop (8); autoR = r.removeFromTop (16); r.removeFromTop (16);
        listenLabelR = r.removeFromTop (14); r.removeFromTop (8);
        {
            auto lm = r.removeFromTop (dim::btnH);
            const int hw = (lm.getWidth() - dim::btnGap) / 2;
            bypassBtn.setBounds (lm.removeFromLeft (hw)); lm.removeFromLeft (dim::btnGap); matchBtn.setBounds (lm);
        }
        progLabelR = r.removeFromBottom (14); r.removeFromBottom (6);
        progBarR = r.removeFromBottom (3); r.removeFromBottom (10);
        hintBtn.setBounds (r.removeFromBottom (dim::btnH)); r.removeFromBottom (6);
        r.removeFromTop (8); hintTextR = r;
    }
}

juce::AudioProcessorEditor* BusProcessor::createEditor() { return new BusEditor (*this); }
