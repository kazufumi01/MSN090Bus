// Copyright (c) Johan Plus Kei, Kazufumi Nishida
// Renders the editor to PNG: My Mix (compressing), and Lessons 2-1 (judged), 1-3.
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"

static void run (BusProcessor& p, double sec)
{
    juce::AudioBuffer<float> b (2, 512); juce::MidiBuffer midi;
    for (int k = 0; k < (int) (sec * 48000 / 512); ++k)
    {
        if (p.isMyMix()) for (int c = 0; c < 2; ++c) for (int i = 0; i < 512; ++i)   // a kick-like input in My Mix
        { const double t = (double) ((k * 512 + i) % 24000) / 48000.0; b.setSample (c, i, (float) (0.8 * std::sin (2 * 3.14159265 * 60.0 * t) * std::exp (-t * 12.0) + 0.05 * std::sin (2 * 3.14159265 * 440.0 * t))); }
        else b.clear();
        p.processBlock (b, midi);
    }
}
static void setP (BusProcessor& p, const char* id, float v) { auto* q = p.apvts.getParameter (id); q->setValueNotifyingHost (q->convertTo0to1 (v)); }
static void shot (BusProcessor& p, const juce::File& f, int help = -1)
{
    BusEditor ed (p); ed.setBounds (0, 0, BusView::kW, BusView::kH);
    ed.tickForSnapshot();
    if (help >= 0) ed.previewHelp (help);
    auto img = ed.createComponentSnapshot (ed.getLocalBounds(), true, 2.0f);
    f.deleteFile(); juce::FileOutputStream os (f); juce::PNGImageFormat().writeImageToStream (img, os);
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const juce::File dir (juce::File::getCurrentWorkingDirectory().getChildFile (argc > 1 ? argv[1] : "shots"));
    dir.createDirectory();
    auto& prefs = ZoomPrefs::file();
    const auto savedPassed = prefs.getValue ("MSN090Bus.passed"), savedHints = prefs.getValue ("MSN090Bus.hints");
    {
        BusProcessor p; p.setPlayConfigDetails (2, 2, 48000.0, 512); p.prepareToPlay (48000.0, 512);
        p.setRole (7);
        setP (p, pid::thr, -24.0f); setP (p, pid::ratio, 4.0f); setP (p, pid::makeup, 3.0f); setP (p, pid::eqMid, -1.5f); setP (p, pid::eqHigh, 1.5f);
        run (p, 8.0); shot (p, dir.getChildFile ("mymix.png"));
    }
    {
        BusProcessor p; p.setPlayConfigDetails (2, 2, 48000.0, 512); p.prepareToPlay (48000.0, 512);
        p.setMode (jpk::lab::Mode::Lessons); p.setMission (0); p.setLevel (1); p.setPlaying (true);
        setP (p, pid::thr, -14.0f); run (p, 9.0); p.judge(); p.openHint(); p.openHint();
        shot (p, dir.getChildFile ("lesson_9-1.png"));
        shot (p, dir.getChildFile ("help_match.png"), 1); shot (p, dir.getChildFile ("help_curve.png"), 0); p.setJapanese (false); shot (p, dir.getChildFile ("help_knob_en.png"), 2); p.setJapanese (true);
        p.setMission (1); setP (p, pid::attack, 20.0f); setP (p, pid::release, 80.0f); run (p, 9.0);
        shot (p, dir.getChildFile ("lesson_9-2.png"));
        p.setMission (2); setP (p, pid::eqMid, -1.5f); run (p, 9.0);
        shot (p, dir.getChildFile ("lesson_9-3.png"));
        p.setMission (3); setP (p, pid::eqHigh, 1.5f); run (p, 9.0); p.judge();
        shot (p, dir.getChildFile ("lesson_9-4.png"));
    }
    prefs.setValue ("MSN090Bus.passed", savedPassed); prefs.setValue ("MSN090Bus.hints", savedHints); prefs.saveIfNeeded();
    std::printf ("shots written to %s\n", dir.getFullPathName().toRawUTF8());
    return 0;
}
