// Engine self-test: the rules of the grid, the approved fixes, On Play, and a long stuck-note fuzz.
// (That the melody equals the script is checked separately by tools/parity/compare.js.)
#include "wl/Engine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

static long long checks = 0, failures = 0;
#define CHECK(c, ...) do { ++checks; if (! (c)) { if (++failures <= 20) { std::printf ("FAIL line %d: %s  ", __LINE__, #c); std::printf (__VA_ARGS__); std::printf ("\n"); } } } while (0)

struct Ev { int offset; double beat; bool on; int pitch, velocity; };

struct Host : wl::Sink
{
    wl::Engine engine;
    wl::Params p;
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

static void everyStep (wl::Params& p) { p.phraseRest = 0; p.lengthVariety = 0; p.motifProb = 0; }

static void testGrid()
{
    for (int rate = 0; rate < wl::kNumRates; ++rate)
    {
        Host h; h.p.rate = rate;
        h.playTo (8.0);
        CHECK (! h.ons().empty() && h.ons()[0].beat == 0.0 && h.ons()[0].offset == 0, "rate %d: the first step is played", rate);
        for (auto& e : h.ons())
        {
            const double k = e.beat / wl::kRateBeats[rate];
            CHECK (std::fabs (k - std::round (k)) < 1e-6, "rate %d: note off the grid at %f", rate, e.beat);
        }
    }
    // default length of a note: 80 % of its ticks
    Host h; everyStep (h.p); h.playTo (4.0);
    CHECK (h.out.size() > 4 && h.out[0].on && ! h.out[1].on && std::fabs (h.out[1].beat - 0.2) < 1e-9, "gate 80%% of a 1/16");
    // Rate changed while playing: stays on the grid (approved fix 2)
    Host r; everyStep (r.p); r.playTo (1.3); r.p.rate = 0; r.playTo (8.0);
    for (auto& e : r.ons()) if (e.beat > 1.3) CHECK (std::fabs (e.beat - std::round (e.beat)) < 1e-9, "1/4 after 1/16 on the beat: %f", e.beat);
    CHECK (r.ons().back().beat == 7.0, "still playing");
}

static void testCycle()
{
    // The walk carries on across a cycle, so a cycled run (2-beat cycle, whole steps) must give exactly the notes of a
    // straight run: no step lost or doubled at the cycle point, however Logic cuts its blocks.
    for (const bool split : { true, false })
        for (const int n : { 64, 480, 512, 1024, 4096 })
        {
            Host straight; straight.p.seed = 31; straight.ppq = 4.0; straight.playTo (4.0 + 16.0, 480);
            Host h; h.p.seed = 31; h.looping = true; h.loopStart = 4.0; h.loopEnd = 6.0; h.ppq = 4.0;
            const double pps = h.bpm / 60.0 / h.sr;
            int wraps = 0;
            while (wraps < 8)
            {
                const size_t first = h.out.size();
                const bool straddles = ! split && h.ppq + n * pps > h.loopEnd + 1e-9;
                int size = n;
                if (split && h.ppq + n * pps > h.loopEnd) size = (int) std::llround ((h.loopEnd - h.ppq) / pps);
                h.run (size);
                for (size_t j = first; j < h.out.size(); ++j)
                    if (h.out[j].on) CHECK (h.out[j].beat < h.loopEnd - 1e-9, "no note starts at or after the cycle end (%f)", h.out[j].beat);
                if (h.ppq >= h.loopEnd - 1e-9)
                {
                    if (straddles) CHECK (h.sounding() == 0, "a block over the cycle end leaves nothing sounding");
                    h.ppq = h.loopStart + std::max (0.0, h.ppq - h.loopEnd); ++wraps;
                }
            }
            const auto a = straight.ons(), b = h.ons();
            CHECK (a.size() == b.size(), "block %d split %d: %d notes cycled, %d straight", n, split ? 1 : 0, (int) b.size(), (int) a.size());
            for (size_t i = 0; i < std::min (a.size(), b.size()); ++i)
                CHECK (a[i].pitch == b[i].pitch && a[i].velocity == b[i].velocity, "block %d split %d: note %d differs", n, split ? 1 : 0, (int) i);
            CHECK (h.problems == 0 && h.badOffset == 0, "cycle: %d note problems, %d bad offsets", h.problems, h.badOffset);
        }
}

static std::vector<int> tune (Host& h, double from, double to, int n = 512)
{
    const size_t first = h.out.size();
    h.ppq = from; h.playing = true; h.playTo (to, n);
    std::vector<int> v;
    for (size_t i = first; i < h.out.size(); ++i) if (h.out[i].on) { v.push_back (h.out[i].pitch); v.push_back (h.out[i].velocity); v.push_back ((int) std::llround (h.out[i].beat * 960)); }
    return v;
}
static void stop (Host& h) { h.playing = false; h.run (256); h.run (256); }

static void testOnPlay()
{
    Host h; h.p.seed = 1234;
    const auto a = tune (h, 0.0, 32.0);
    stop (h); CHECK (h.sounding() == 0, "stop ends everything");
    CHECK (tune (h, 0.0, 32.0) == a, "From Seed: the same tune again");
    stop (h);
    CHECK (tune (h, 0.0, 32.0, 97) == a, "and at any block size");
    stop (h); h.p.fromSeed = false;
    CHECK (tune (h, 0.0, 32.0) != a, "Carry On: it continues");
    Host b; b.p.seed = 1235; CHECK (tune (b, 0.0, 32.0) != a, "another Seed, another tune");
    // Logic does not run the plugin while stopped, but resets it: pressing Play again still starts from the seed
    Host c; c.p.seed = 1234;
    CHECK (tune (c, 0.0, 32.0) == a, "a fresh instance gives the seed's tune");
    Host d; d.p.seed = 1234; tune (d, 0.0, 7.3); d.engine.reset();
    CHECK (tune (d, 0.0, 32.0) == a, "reset then a move = a fresh start from the seed");
    CHECK (d.problems == 0 && d.sounding() <= 1, "reset ends the notes (%d problems)", d.problems);
    // a reset in the middle of continuous playback does not restart the melody or repeat a step
    Host e; e.p.seed = 1234; auto first = tune (e, 0.0, 16.0); e.engine.reset(); auto rest = tune (e, e.ppq, 32.0);
    first.insert (first.end(), rest.begin(), rest.end());
    CHECK (first == a, "reset during playback: the melody goes on");
    // Seed changed while playing: starts again from it
    Host f; f.p.seed = 5; tune (f, 0.0, 8.0); f.p.seed = 1234; tune (f, f.ppq, 16.0); stop (f);
    CHECK (tune (f, 0.0, 32.0) == a, "after a Seed change, Play gives the new seed's tune");
}

static void testFold()
{
    // approved fix 3: a smaller scale in the middle of a phrase never jumps above the range
    int tried = 0;
    for (uint32_t seed = 1; seed <= 600; ++seed)
    {
        Host h; h.p.seed = seed; h.p.scale = 27; h.p.octaveRange = 3; h.playTo (5.0);
        h.p.scale = 16;
        const size_t first = h.out.size();
        h.playTo (12.0);
        for (size_t i = first; i < h.out.size(); ++i) if (h.out[i].on) { CHECK (h.out[i].pitch <= 36 + 33, "seed %u: %d above the range", seed, h.out[i].pitch); ++tried; }
    }
    CHECK (tried > 5000, "enough notes (%d)", tried);
}

static void testReseed()
{
    Host a; a.p.seed = 99; Host b; b.p.seed = 99;
    a.playTo (4.0, 480); b.playTo (4.0, 480);
    a.run (480, { { wl::Command::Type::Reseed, 0 } }); b.run (480);
    a.playTo (20.0, 480); b.playTo (20.0, 480);
    CHECK (a.out.size() != b.out.size() || ! std::equal (a.out.begin(), a.out.end(), b.out.begin(), [] (const Ev& x, const Ev& y) { return x.pitch == y.pitch && x.beat == y.beat; }), "reseed changes the walk");
    CHECK (a.problems == 0, "reseed: %d problems", a.problems);
    Host c; c.p.seed = 7; c.playTo (2.0, 480); c.run (480, { { wl::Command::Type::AllOff, 100 } });
    CHECK (c.problems == 0 && c.badOffset == 0, "all notes off inside a block");
}

static void fuzz()
{
    std::mt19937 g (12345);
    auto r = [&] (int a, int b) { return std::uniform_int_distribution<int> (a, b) (g); };
    long long events = 0, ons = 0;
    for (int run = 0; run < 1500; ++run)
    {
        Host h;
        h.sr = r (0, 1) ? 44100.0 : 96000.0; h.bpm = r (40, 240);
        for (int i = 0; i < 400; ++i)
        {
            if (r (0, 9) == 0)
            {
                wl::Params& p = h.p;
                p.root = r (0, 11); p.scale = r (0, 27); p.baseOctave = r (1, 6); p.octaveRange = r (1, 3); p.rate = r (0, 5);
                p.stability = r (0, 100); p.lengthMin = r (2, 12); p.lengthMax = r (2, 16); p.cadencePull = r (0, 100); p.phraseRest = r (0, 8);
                p.motifProb = r (0, 100); p.motifVariation = r (0, 100); p.lengthVariety = r (0, 100); p.velocityBase = r (1, 127);
                p.velocityVariance = r (0, 60); p.gate = r (10, 100);
                if (r (0, 5) == 0) p.seed = (uint32_t) r (1, 9999);
                p.fromSeed = r (0, 1) != 0;
            }
            if (r (0, 30) == 0) h.playing = ! h.playing;
            if (r (0, 30) == 0) h.ppq = r (-8, 64) * 0.25 + (r (0, 1) ? 0.0 : r (0, 999) / 1000.0);
            if (r (0, 60) == 0) { h.looping = ! h.looping; h.loopStart = r (0, 8); h.loopEnd = h.loopStart + r (1, 8) * 0.5; }
            if (r (0, 50) == 0) h.engine.reset();
            const int n = r (0, 20) == 0 ? r (0, 1) : r (2, 4096);
            std::vector<wl::Command> c;
            if (r (0, 20) == 0) c.push_back ({ r (0, 1) ? wl::Command::Type::Reseed : wl::Command::Type::AllOff, r (0, std::max (0, n - 1)) });
            if (r (0, 25) == 0)
            {
                h.current = n; h.lastOffset = 0;
                h.engine.bypass (h.block (n), h);
                if (h.playing) h.ppq += n * h.bpm / 60.0 / h.sr;
                CHECK (h.sounding() == 0, "bypass ends everything");
            }
            else
                h.run (n, c);
            if (! h.playing) CHECK (h.sounding() == 0 || n == 0, "stopped: nothing sounds");
            CHECK (h.sounding() == h.engine.soundingCount(), "the keeper's record matches what was sent");
            if (h.looping && h.ppq >= h.loopEnd && h.ppq < h.loopEnd + 2.0) h.ppq = h.loopStart + (r (0, 1) ? h.ppq - h.loopEnd : 0.0);
        }
        h.playing = false; h.run (64);
        CHECK (h.sounding() == 0 && h.problems == 0, "run %d: %d sounding after stop, %d problems", run, h.sounding(), h.problems);
        CHECK (h.badOffset == 0, "run %d: %d events outside their block or out of order", run, h.badOffset);
        events += (long long) h.out.size(); ons += (long long) h.ons().size();
    }
    std::printf ("stuck-note fuzz: 600,000 blocks, %lld notes started, every one ended once\n", ons);
    CHECK (ons > 40000, "the fuzz played enough (%lld)", ons);
}

int main()
{
    testGrid();
    testCycle();
    testOnPlay();
    testFold();
    testReseed();
    fuzz();
    std::printf ("engine tests: %lld checks, %lld failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
