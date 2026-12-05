// What both engine test files share: the checker and a pretend Logic around the engine.
#pragma once

#include "wl/Engine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

inline long long checks = 0, failures = 0;
#define CHECK(c, ...) do { ++checks; if (! (c)) { if (++failures <= 20) { std::printf ("FAIL line %d: %s  ", __LINE__, #c); std::printf (__VA_ARGS__); std::printf ("\n"); } } } while (0)

struct Ev { int offset; double beat; bool on; int pitch, velocity; };

struct Host : wl::Sink
{
    wl::Engine engine;
    wl::Params p;
    std::vector<int> passed;                 // refs of the player's messages passed on, in order
    void through (int offset, int ref) override { passed.push_back (ref); if (offset < lastOffset) ++badOffset; lastOffset = offset; }
    std::vector<Ev> out;
    int on[128] {};
    int problems = 0, badOffset = 0, current = 0, lastOffset = 0;
    double ppq = 0.0, bpm = 120.0, sr = 48000.0;
    bool playing = true, looping = false;
    double loopStart = 0.0, loopEnd = 4.0;
    void note (int offset, double beat, bool isOn, int pitch, int velocity) override
    {
        out.push_back ({ offset, beat, isOn, pitch, velocity });
        if (offset < 0 || offset > std::max (0, current - 1) || offset < lastOffset) ++badOffset;
        lastOffset = offset;
        if (pitch < 0 || pitch > 127) { ++problems; return; }
        if (isOn) { if (on[pitch] || velocity < 1 || velocity > 127) ++problems; on[pitch] = 1; }
        else      { if (! on[pitch]) ++problems; on[pitch] = 0; }
    }
    wl::Block block (int n) const
    {
        wl::Block b;
        b.playing = playing; b.havePosition = true; b.ppq = ppq; b.bpm = bpm; b.sampleRate = sr; b.numSamples = n;
        b.looping = looping; b.loopStart = loopStart; b.loopEnd = loopEnd;
        return b;
    }
    void run (int n, const std::vector<wl::Command>& c = {})
    {
        current = n; lastOffset = 0;
        engine.process (p, block (n), c.data(), (int) c.size(), *this);
        if (playing) ppq += n * bpm / 60.0 / sr;
    }
    // play to a song position in blocks of the given size, cutting at the cycle end as Logic does (split = true)
    void playTo (double end, int n = 512, bool split = false)
    {
        while (ppq < end - 1e-9)
        {
            const double pps = bpm / 60.0 / sr;
            int size = std::max (1, std::min (n, (int) std::llround ((end - ppq) / pps)));
            if (looping && split && ppq < loopEnd - 1e-9) size = std::max (1, std::min (size, (int) std::llround ((loopEnd - ppq) / pps)));
            run (size);
            if (looping && ppq >= loopEnd - 1e-9) return;
        }
    }
    int sounding() const { int n = 0; for (int v : on) n += v; return n; }
    std::vector<Ev> ons() const { std::vector<Ev> v; for (auto& e : out) if (e.on) v.push_back (e); return v; }
};

inline void everyStep (wl::Params& p) { p.phraseRest = 0; p.lengthVariety = 0; p.motifProb = 0; }

