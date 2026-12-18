// Copyright (c) Johan Plus Kei, Kazufumi Nishida
// Processor-level tests: T1 bit-exact at defaults, T9 latency 0, T8 mode snapshot + state round trip, makeup, guide lamps.
#include "PluginProcessor.h"
#include <cstdio>
#include <random>
#include <string>

static int fails = 0;
#define CHECK(c, msg) do { const bool ok_ = (c); std::printf("  %-62s %s\n", msg, ok_ ? "OK" : "FAIL"); if (! ok_) ++fails; } while (0)

static void setP (BusProcessor& p, const char* id, float plain)
{
    auto* q = p.apvts.getParameter (id);
    q->setValueNotifyingHost (q->convertTo0to1 (plain));
}

static juce::AudioBuffer<float> noise (int n, float amp, unsigned seed)
{
    std::mt19937 g (seed); std::uniform_real_distribution<float> d (-1.0f, 1.0f);
    juce::AudioBuffer<float> b (2, n);
    for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) b.setSample (c, i, d (g) * amp);
    return b;
}

int main()
{
    juce::ScopedJuceInitialiser_GUI init;
    const double fs = 48000.0;
    juce::MidiBuffer midi;

    std::printf ("T1 defaults are bit exact\n");
    {
        BusProcessor p; p.setPlayConfigDetails (2, 2, fs, 256); p.prepareToPlay (fs, 256);
        auto in = noise (256 * 40, 0.5f, 1); auto out = in;
        bool same = true;
        for (int pos = 0; pos < in.getNumSamples(); pos += 256)
        {
            juce::AudioBuffer<float> blk (out.getArrayOfWritePointers(), 2, pos, 256);
            p.processBlock (blk, midi);
        }
        for (int c = 0; c < 2; ++c) for (int i = 0; i < in.getNumSamples(); ++i) same &= (in.getSample (c, i) == out.getSample (c, i));
        CHECK (same, "ratio 1:1, makeup 0, output == input");
        CHECK (p.getLatencySamples() == 0, "T9 latency 0");
    }

    std::printf ("Compression and makeup\n");
    {
        BusProcessor p; p.setPlayConfigDetails (2, 2, fs, 256); p.prepareToPlay (fs, 256);
        setP (p, pid::thr, -30.0f); setP (p, pid::ratio, 4.0f);
        auto in = noise (48000 * 8, 0.5f, 2); auto out = in;
        for (int pos = 0; pos + 256 <= in.getNumSamples(); pos += 256)
        {
            juce::AudioBuffer<float> blk (out.getArrayOfWritePointers(), 2, pos, 256);
            p.processBlock (blk, midi);
        }
        const auto r = p.reading();
        CHECK (r.valid && r.grPk > 5.0f, "GR is measured when the threshold is low");
        const float rmsIn = in.getRMSLevel (0, 0, in.getNumSamples()), rmsOut = out.getRMSLevel (0, 0, in.getNumSamples());
        CHECK (rmsOut < rmsIn, "output is quieter than input");
        // makeup +6 dB: after 1 s the level difference to makeup 0 is 6 dB
        setP (p, pid::makeup, 6.0f);
        auto out2 = in;
        for (int pos = 0; pos + 256 <= in.getNumSamples(); pos += 256)
        {
            juce::AudioBuffer<float> blk (out2.getArrayOfWritePointers(), 2, pos, 256);
            p.processBlock (blk, midi);
        }
        const float d = juce::Decibels::gainToDecibels (out2.getRMSLevel (0, 48000 * 6, 48000) / out.getRMSLevel (0, 48000 * 6, 48000));
        std::printf ("    makeup +6 dB gives %.2f dB\n", d);
        CHECK (std::abs (d - 6.0f) < 0.3f, "makeup +6 dB = +6 dB (±0.3)");
    }

    std::printf ("Bypass and mono input\n");
    {
        BusProcessor p; p.setPlayConfigDetails (1, 2, fs, 256); p.prepareToPlay (fs, 256);
        setP (p, pid::thr, -30.0f); setP (p, pid::ratio, 8.0f); setP (p, pid::bypass, 1.0f);
        auto in = noise (256, 0.5f, 3); juce::AudioBuffer<float> io (2, 256); io.clear();
        io.copyFrom (0, 0, in, 0, 0, 256);
        auto ref = io;
        for (int k = 0; k < 20; ++k) { io.copyFrom (0, 0, in, 0, 0, 256); p.processBlock (io, midi); }
        bool same = true; for (int i = 0; i < 256; ++i) same &= (io.getSample (0, i) == in.getSample (0, i));
        CHECK (same, "bypass passes the input unchanged");
    }

    std::printf ("T8 mode snapshot and state\n");
    {
        BusProcessor p; p.setPlayConfigDetails (2, 2, fs, 256); p.prepareToPlay (fs, 256);
        setP (p, pid::thr, -24.0f); setP (p, pid::ratio, 6.0f); setP (p, pid::attack, 20.0f);
        p.setMode (jpk::lab::Mode::Lessons);
        CHECK (std::abs (p.apvts.getRawParameterValue (pid::ratio)->load() - 4.0f) < 1e-3f, "Lessons starts at mission 9-1 start values (ratio 4)");
        setP (p, pid::thr, -10.0f);
        p.setMode (jpk::lab::Mode::MyMix);
        CHECK (std::abs (p.apvts.getRawParameterValue (pid::thr)->load() + 24.0f) < 0.11f
            && std::abs (p.apvts.getRawParameterValue (pid::ratio)->load() - 6.0f) < 0.11f
            && std::abs (p.apvts.getRawParameterValue (pid::attack)->load() - 20.0f) < 0.3f, "My Mix values come back after Lessons");
        juce::MemoryBlock mb; p.setMode (jpk::lab::Mode::Lessons); p.getStateInformation (mb);
        BusProcessor q; q.setPlayConfigDetails (2, 2, fs, 256); q.prepareToPlay (fs, 256);
        q.setStateInformation (mb.getData(), (int) mb.getSize());
        CHECK (q.isMyMix(), "a saved Lessons session opens in My Mix (DAW)");
        CHECK (std::abs (q.apvts.getRawParameterValue (pid::ratio)->load() - 6.0f) < 0.11f, "and your values are restored");
    }

    std::printf ("Guide lamps\n");
    {
        BusProcessor p; p.setPlayConfigDetails (2, 2, fs, 256); p.prepareToPlay (fs, 256);
        auto g0 = p.guideItems();
        CHECK (! g0.empty() && g0[0].lamp == jpk::lab::Lamp::Off, "ratio 1:1: no lamp");
        setP (p, pid::thr, -40.0f); setP (p, pid::ratio, 10.0f);
        auto in = noise (48000 * 8, 0.5f, 4);
        for (int pos = 0; pos + 256 <= in.getNumSamples(); pos += 256)
        {
            juce::AudioBuffer<float> blk (in.getArrayOfWritePointers(), 2, pos, 256);
            p.processBlock (blk, midi);
        }
        auto g1 = p.guideItems();
        CHECK (g1[0].lamp == jpk::lab::Lamp::Red, "heavy compression: GR lamp red");
    }

    std::printf ("Bus EQ\n");
    {   // the EQ does what the display says: a 300 Hz sine and a 1 kHz sine through MID -3 dB; flat EQ is bit exact (T1 above)
        auto sineRms = [&] (double hz, float midDb, float highDb)
        {
            BusProcessor p; p.setPlayConfigDetails (2, 2, fs, 256); p.prepareToPlay (fs, 256);
            setP (p, pid::eqMid, midDb); setP (p, pid::eqHigh, highDb);
            juce::AudioBuffer<float> in (2, 48000 * 3);
            for (int c = 0; c < 2; ++c) for (int i = 0; i < in.getNumSamples(); ++i) in.setSample (c, i, (float) (0.1 * std::sin (2.0 * 3.14159265358979 * hz * i / fs)));
            auto out = in;
            for (int pos = 0; pos + 256 <= in.getNumSamples(); pos += 256)
            { juce::AudioBuffer<float> blk (out.getArrayOfWritePointers(), 2, pos, 256); p.processBlock (blk, midi); }
            return juce::Decibels::gainToDecibels (out.getRMSLevel (0, 48000, 48000) / in.getRMSLevel (0, 48000, 48000));
        };
        const float a300 = sineRms (300.0, -3.0f, 0.0f), a1k = sineRms (1000.0, -3.0f, 0.0f), a16k = sineRms (16000.0, 0.0f, 3.0f);
        std::printf ("    MID -3: 300 Hz %.2f dB, 1 kHz %.2f dB;  HIGH +3: 16 kHz %.2f dB\n", a300, a1k, a16k);
        CHECK (std::abs (a300 + 3.0f) < 0.1f, "MID -3 dB cuts 300 Hz by 3 dB");
        CHECK (std::abs (a1k) < 1.0f, "MID -3 dB leaves 1 kHz nearly alone");
        CHECK (a16k > 2.5f && a16k < 3.2f, "HIGH +3 dB lifts 16 kHz by about 3 dB");
    }

    std::printf ("Lessons\n");
    auto runSec = [&] (BusProcessor& p, double sec)
    {
        juce::AudioBuffer<float> b (2, 256);
        for (int k = 0; k < (int) (sec * fs / 256); ++k) { b.clear(); p.processBlock (b, midi); }
        return b;
    };
    auto fresh = [&] (BusProcessor& p, int mission)
    {
        p.setPlayConfigDetails (2, 2, fs, 256); p.prepareToPlay (fs, 256);
        p.setMode (jpk::lab::Mode::Lessons); p.setMission (mission);
    };
    {
        BusProcessor p; fresh (p, 0);
        auto silent = runSec (p, 0.2);
        CHECK (silent.getMagnitude (0, 256) == 0.0f, "stopped: silence");
        p.setPlaying (true); runSec (p, 8.0);
        CHECK (p.reading().valid, "playing: meter has numbers");
        CHECK (! p.toolFree (pid::ratio) && p.toolFree (pid::thr) && ! p.toolFree (pid::eqMid), "9-1: only threshold is free (ratio and EQ locked)");
        auto gr = [&] (float ratioParam) { BusProcessor q; fresh (q, 0); setP (q, pid::thr, -22.0f); setP (q, pid::ratio, ratioParam); setP (q, pid::eqMid, 5.0f); q.setPlaying (true); runSec (q, 8.0); return q.reading().grPk; };
        const float g4 = gr (4.0f), g12 = gr (12.0f);
        std::printf ("    GRpk with ratio param 4 / 12: %.3f / %.3f dB\n", g4, g12);
        CHECK (std::abs (g4 - g12) < 1.0e-4f, "locked ratio / EQ cannot be changed");
    }
    {   // 9-3 / 9-4: locks and the exact scoring
        BusProcessor p; fresh (p, 2); p.setPlaying (true); runSec (p, 8.0);
        CHECK (p.toolFree (pid::eqMid) && ! p.toolFree (pid::eqHigh) && ! p.toolFree (pid::thr), "9-3: only MID is free");
        setP (p, pid::eqHigh, 6.0f); setP (p, pid::eqMid, -1.5f); runSec (p, 3.0);
        CHECK (std::abs (p.effective2 (pid::eqHigh)) < 1e-6f, "9-3: locked HIGH is held at 0 whatever the parameter says");
        auto s0 = p.currentScore(); CHECK (s0.valid && ! s0.passed, "9-3: right EQ but no Bypass listening yet: not passed");
        setP (p, pid::bypass, 1.0f); runSec (p, 1.0); setP (p, pid::bypass, 0.0f); runSec (p, 3.0);
        auto s1 = p.currentScore(); CHECK (s1.valid && s1.passed, "9-3: MID -1.5 dB + Bypass compared: passed");
        std::printf ("    9-3 score %.0f, MID response %.2f dB\n", s1.score, s1.items[0].yours);
    }
    std::printf ("  sweeps (printed): 9-1 thr -> GRpk; 9-2 attack/release -> head-through / recovery\n");
    for (int st = 0; st < 5; ++st)
    {
        BusProcessor p; fresh (p, 0); p.setStyle (st); p.setPlaying (true);
        std::string row = "    9-1 style " + std::to_string (st) + ":";
        for (float thr = -4.0f; thr >= -40.0f; thr -= 4.0f)
        { setP (p, pid::thr, thr); runSec (p, 9.0); char b[64]; std::snprintf (b, sizeof b, "  %.0f:%.1f", thr, p.reading().grPk); row += b; }
        std::printf ("%s\n", row.c_str());
    }
    {   // 9-2 on drums: kick onsets are found
        BusProcessor p; fresh (p, 1); p.setPlaying (true); runSec (p, 9.0);
        const auto o = p.onsetReading();
        CHECK (o.valid && o.hits >= 2, "9-2: kick hits found for head-through / recovery");
        std::printf ("    head-through %.2f, recovery %.2f dB, hits %d\n", o.headThrough, o.recoveryDb, o.hits);
    }

    std::printf ("Calibration: every mission has an answer (advanced tolerance) and the start state does not pass\n");
    for (int mi = 0; mi < 4; ++mi)
    {
        const auto& ms = bm::missionAt (mi);
        for (int st = 0; st < 5; ++st)
        {
            BusProcessor p; fresh (p, mi); p.setStyle (st); p.setLevel (2); p.setPlaying (true);
            runSec (p, 12.0);
            const auto s0 = p.currentScore();
            const bool startPasses = s0.valid && s0.passed;
            float best = 0.0f; juce::String how;
            auto tryNow = [&] (const juce::String& d) { runSec (p, 9.0); const auto s = p.currentScore(); if (s.valid && s.score > best) { best = s.score; how = d; } };
            if (ms.needsBypass) { setP (p, pid::bypass, 1.0f); runSec (p, 1.0); setP (p, pid::bypass, 0.0f); runSec (p, 2.0); }
            if (mi == 0) { for (float thr = -2.0f; thr >= -40.0f; thr -= 1.0f) { setP (p, pid::thr, thr); tryNow ("thr " + juce::String (thr, 0)); } }
            else if (mi == 1)
            {
                for (float at : { 5.0f, 10.0f, 15.0f, 20.0f, 30.0f, 40.0f, 60.0f, 80.0f })
                    for (float rel : { 40.0f, 60.0f, 80.0f, 100.0f, 150.0f, 200.0f })
                    { setP (p, pid::attack, at); setP (p, pid::release, rel); tryNow ("attack " + juce::String (at, 0) + " release " + juce::String (rel, 0)); }
            }
            else if (mi == 2) { for (float g = 0.0f; g >= -4.0f; g -= 0.1f) { setP (p, pid::eqMid, g); tryNow ("mid " + juce::String (g, 1)); } }
            else { for (float g = 0.0f; g <= 4.0f; g += 0.1f) { setP (p, pid::eqHigh, g); tryNow ("high " + juce::String (g, 1)); } }
            std::printf ("    %s style %d: start passes=%d, best %.0f (%s)\n", ms.code, st, (int) startPasses, best, how.toRawUTF8());
            CHECK (! startPasses && best >= 60.0f, (juce::String (ms.code) + " style " + juce::String (st) + ": start fails, an answer passes").toRawUTF8());
        }
    }

    std::printf (fails == 0 ? "\nALL OK\n" : "\n%d FAILED\n", fails);
    return fails == 0 ? 0 : 1;
}
