// The five extras of 0.2.0, and the proof that at their defaults 0.2.0 plays exactly as 0.1.0 (a frozen copy of it).
#include "host.h"
#include "wl010/Engine.h"

namespace
{
using Cmd = wl::Command;
Cmd cmd (Cmd::Type t, int offset, int value = 0, int channel = 0, int ref = -1) { return { t, offset, value, channel, ref }; }

// ------------------------------------------------------------------------------------------------ defaults = 0.1.0

struct Old : wl010::Sink
{
    wl010::Engine engine;
    std::vector<Ev> out;
    void note (int offset, double beat, bool on, int pitch, int velocity) override { out.push_back ({ offset, beat, on, pitch, velocity }); }
};

void testFrozen()
{
    std::mt19937 g (2020);
    auto r = [&] (int a, int b) { return std::uniform_int_distribution<int> (a, b) (g); };
    long long compared = 0;
    for (int run = 0; run < 1200; ++run)
    {
        Host h; Old o; wl010::Params q;
        h.sr = r (0, 1) ? 44100.0 : 48000.0; h.bpm = r (40, 220);
        for (int i = 0; i < 500; ++i)
        {
            if (i == 0 || r (0, 14) == 0)
            {
                if (i > 0 || run % 8 != 0)      // every eighth run starts on the defaults
                {
                    q.root = r (0, 11); q.scale = r (0, 27); q.baseOctave = r (1, 6); q.octaveRange = r (1, 3); q.rate = r (0, 5);
                    q.stability = r (0, 100); q.lengthMin = r (2, 12); q.lengthMax = r (2, 16); q.cadencePull = r (0, 100); q.phraseRest = r (0, 8);
                    q.motifProb = r (0, 100); q.motifVariation = r (0, 100); q.lengthVariety = r (0, 100); q.velocityBase = r (1, 127);
                    q.velocityVariance = r (0, 60); q.gate = r (10, 100); q.seed = r (0, 6) == 0 ? (uint32_t) r (1, 9999) : q.seed; q.fromSeed = r (0, 1) != 0;
                }
                wl::Params& p = h.p;        // the five extras stay at their defaults (Notes In acts only through keys)
                p.root = q.root; p.scale = q.scale; p.baseOctave = q.baseOctave; p.octaveRange = q.octaveRange; p.rate = q.rate;
                p.stability = q.stability; p.lengthMin = q.lengthMin; p.lengthMax = q.lengthMax; p.cadencePull = q.cadencePull;
                p.phraseRest = q.phraseRest; p.motifProb = q.motifProb; p.motifVariation = q.motifVariation; p.lengthVariety = q.lengthVariety;
                p.velocityBase = q.velocityBase; p.velocityVariance = q.velocityVariance; p.gate = q.gate; p.seed = q.seed; p.fromSeed = q.fromSeed;
            }
            if (r (0, 40) == 0) h.playing = ! h.playing;
            if (r (0, 60) == 0) h.ppq = r (-8, 64) * 0.25 + (r (0, 1) ? 0.0 : r (0, 999) / 1000.0);
            if (r (0, 80) == 0) { h.looping = ! h.looping; h.loopStart = r (0, 8); h.loopEnd = h.loopStart + r (1, 8) * 0.5; }
            if (r (0, 70) == 0) { h.engine.reset(); o.engine.reset(); }
            const int n = r (0, 20) == 0 ? r (0, 1) : r (2, 3000);
            const wl::Block b = h.block (n);
            wl010::Block c;
            c.playing = b.playing; c.havePosition = b.havePosition; c.ppq = b.ppq; c.bpm = b.bpm; c.sampleRate = b.sampleRate;
            c.numSamples = n; c.looping = b.looping; c.loopStart = b.loopStart; c.loopEnd = b.loopEnd;
            std::vector<Cmd> mine; std::vector<wl010::Command> theirs;
            if (r (0, 20) == 0)
            {
                const bool reseed = r (0, 3) != 0; const int at = r (0, std::max (0, n - 1));
                mine.push_back (cmd (reseed ? Cmd::Type::Reseed : Cmd::Type::AllOff, at));
                theirs.push_back ({ reseed ? wl010::Command::Type::Reseed : wl010::Command::Type::AllOff, at });
            }
            if (r (0, 40) == 0)
            {
                h.current = n; h.lastOffset = 0;
                h.engine.bypass (b, h); o.engine.bypass (c, o);
                if (h.playing) h.ppq += n * h.bpm / 60.0 / h.sr;
            }
            else
            {
                h.run (n, mine);
                o.engine.process (q, c, theirs.data(), (int) theirs.size(), o);
            }
            if (h.looping && h.ppq >= h.loopEnd && h.ppq < h.loopEnd + 2.0) h.ppq = h.loopStart + (r (0, 1) ? h.ppq - h.loopEnd : 0.0);
        }
        bool same = h.out.size() == o.out.size();
        for (size_t i = 0; same && i < h.out.size(); ++i)
        {
            const Ev& x = h.out[i]; const Ev& y = o.out[i];
            same = x.offset == y.offset && x.beat == y.beat && x.on == y.on && x.pitch == y.pitch && x.velocity == y.velocity;
        }
        CHECK (same, "run %d: differs from 0.1.0 (%d events, then %d)", run, (int) h.out.size(), (int) o.out.size());
        compared += (long long) h.out.size();
    }
    std::printf ("defaults against the frozen 0.1.0 engine: %lld notes on and off, none different\n", compared);
    CHECK (compared > 100000, "enough compared (%lld)", compared);
}

// ------------------------------------------------------------------------------------------------ Hold

struct Line { int pitch; long long tick; };

std::vector<Line> onsets (Host& h, double from, double to, int n = 512)
{
    const size_t first = h.out.size();
    h.ppq = from; h.playing = true; h.playTo (to, n);
    std::vector<Line> v;
    for (size_t i = first; i < h.out.size(); ++i) if (h.out[i].on) v.push_back ({ h.out[i].pitch, std::llround ((h.out[i].beat - from) * 960) });
    return v;
}
bool samePrefix (const std::vector<Line>& a, const std::vector<Line>& b, size_t n)
{
    if (a.size() < n || b.size() < n) return false;
    for (size_t i = 0; i < n; ++i) if (a[i].pitch != b[i].pitch || a[i].tick != b[i].tick) return false;
    return true;
}
void halt (Host& h) { h.playing = false; h.run (256); h.run (256); }

// the held phrase as it should come out: one round is its notes, then exactly the Rest
void checkLoop (const std::vector<Line>& v, const wl::Phrase& ph, int rest, const char* what)
{
    long long round = rest;
    for (int i = 0; i < ph.size; ++i) round += ph.note[i].ticks;
    const size_t n = (size_t) ph.size;
    CHECK (n > 0 && v.size() > 4 * n, "%s: enough notes (%d)", what, (int) v.size());
    for (size_t i = 0; n > 0 && i + n < v.size(); ++i)
        CHECK (v[i + n].pitch == v[i].pitch && v[i + n].tick - v[i].tick == round * 240, "%s: note %d does not repeat", what, (int) i);
}

void testHold()
{
    for (uint32_t seed = 1; seed <= 60; ++seed)
    {
        const int rest = (int) seed % 5;
        // from the start: the first phrase
        Host a; a.p.seed = seed; a.p.hold = true; a.p.phraseRest = rest;
        const auto va = onsets (a, 0.0, 40.0);
        const wl::Phrase first = a.engine.status().phrase;
        CHECK (a.engine.status().held, "held");
        checkLoop (va, first, rest, "from the start");
        halt (a);
        CHECK (samePrefix (onsets (a, 0.0, 40.0), va, va.size()), "seed %u: held from the start, the same on the next Play", seed);

        // caught in the middle, kept over Stop and Play, saved and brought back
        Host b; b.p.seed = seed; b.p.phraseRest = rest;
        b.playTo (9.0 + seed * 0.37);
        b.p.hold = true;
        b.playTo (b.ppq + 0.01);
        const wl::Phrase caught = b.engine.status().phrase;
        b.playTo (b.ppq + 30.0);
        wl::Phrase kept; int back = 0;
        CHECK (b.engine.heldPhrase (kept, back) && kept.size == caught.size, "the caught phrase is the one kept");
        halt (b);
        const auto vb = onsets (b, 0.0, 40.0);
        checkLoop (vb, caught, rest, "caught");
        CHECK (! vb.empty() && vb[0].tick == 0, "it starts again from its first note");
        Host c; c.p = b.p; c.engine.restoreHeld (kept, back);
        wl::Phrase again; int againBack = 0;
        CHECK (c.engine.heldPhrase (again, againBack) && again.size == kept.size, "a restored phrase is there before the first block");
        CHECK (samePrefix (onsets (c, 0.0, 40.0), vb, vb.size()), "seed %u: a saved held phrase comes back", seed);
        // switched off: the walk goes on
        b.p.hold = false; b.playTo (b.ppq + 60.0);
        CHECK (! b.engine.status().held && ! b.engine.heldPhrase (again, againBack), "let go");
        halt (b);
        Host plain; plain.p.seed = seed; plain.p.phraseRest = rest;
        CHECK (samePrefix (onsets (b, 0.0, 30.0), onsets (plain, 0.0, 30.0), 20), "and Play is the Seed's melody again");
        // a new Seed replaces it
        a.p.seed = seed + 500; halt (a);
        Host d; d.p = a.p;
        CHECK (samePrefix (onsets (a, 0.0, 30.0), onsets (d, 0.0, 30.0), 20), "a new Seed holds its own first phrase");
        CHECK (a.problems + b.problems + c.problems == 0, "hold: note problems");
    }
}

// ------------------------------------------------------------------------------------------------ Motif Memory and Accent

void testMemory()
{
    for (int memory : { 1, 3, 8 })
    {
        int deepest = 0, reuses = 0;
        for (uint32_t seed = 1; seed <= 80; ++seed)
        {
            wl::Params p; p.motifMemory = memory; p.motifProb = 60; p.motifVariation = 0; p.lengthVariety = 100;
            wl::Walker w; w.restart (seed);
            std::vector<wl::Phrase> history;
            for (int i = 0; i < 1500; ++i)
            {
                wl::Played n;
                if (! w.step (p, n) || w.phraseIndex() != 0) continue;
                const int back = w.phraseBack();
                CHECK (back >= 0 && back <= std::min (memory, (int) history.size()) && (back > 0) == w.phraseReused(), "memory %d: back %d", memory, back);
                if (back > 0 && back <= (int) history.size())
                {
                    const wl::Phrase& from = history[history.size() - (size_t) back];
                    bool rhythm = from.size == w.phrase().size;
                    for (int j = 0; rhythm && j < from.size; ++j) rhythm = from.note[j].ticks == w.phrase().note[j].ticks;
                    CHECK (rhythm, "memory %d: the phrase %d back is the one that came back", memory, back);
                    deepest = std::max (deepest, back); ++reuses;
                }
                history.push_back (w.phrase());
            }
        }
        CHECK (deepest == memory && reuses > 1000, "memory %d reaches %d back (%d reuses)", memory, deepest, reuses);
    }
}

void testAccent()
{
    long long loud = 0, quiet = 0;
    for (uint32_t seed = 1; seed <= 100; ++seed)
        for (int accent : { 1, 40, 100 })
        {
            wl::Params p; p.velocityVariance = (int) seed % 30; p.velocityBase = seed % 2 ? 80 : 110;
            wl::Params q = p; q.accent = accent;
            wl::Walker a, b; a.restart (seed); b.restart (seed);
            for (int i = 0; i < 300; ++i)
            {
                wl::Played x, y;
                const bool s = a.step (p, x), t = b.step (q, y);
                CHECK (s == t, "accent keeps the rhythm");
                if (! s || ! t) continue;
                const bool edge = b.phraseIndex() == 0 || b.phraseIndex() == b.phrase().size - 1;
                const int want = std::min (127, x.velocity + (edge ? (int) std::floor (accent * 0.3 + 0.5) : 0));
                CHECK (x.pitch == y.pitch && x.ticks == y.ticks && y.velocity == want, "accent %d: velocity %d, wanted %d", accent, y.velocity, want);
                edge ? ++loud : ++quiet;
            }
        }
    CHECK (loud > 1000 && quiet > 1000, "both kinds of note");
}

// ------------------------------------------------------------------------------------------------ Swing

void testSwing()
{
    for (int rate = 0; rate < wl::kNumRates; ++rate)
        for (int swing : { 1, 33, 50, 75 })
        {
            const double step = wl::kRateBeats[rate], f = rate == wl::kTripletEighths ? 0.0 : swing / 100.0;
            Host h; everyStep (h.p); h.p.hold = true; h.p.rate = rate; h.p.swing = swing; h.p.gate = 100; h.ppq = -2.0;     // (held: no rests at all)
            h.playTo (10.0, 137);
            const auto ons = h.ons();
            CHECK (ons.size() > 10 && std::fabs (ons[0].beat + 2.0) < 1e-9, "swing: the first step");
            for (size_t i = 0; i < ons.size(); ++i)
            {
                const long long k = std::llround (-2.0 / step) + (long long) i;
                const double want = k * step + ((k & 1) != 0 ? f * step : 0.0);
                CHECK (std::fabs (ons[i].beat - want) < 1e-9, "rate %d swing %d: step %d at %f, wanted %f", rate, swing, (int) k, ons[i].beat, want);
            }
            for (size_t i = 0; i + 1 < h.out.size(); ++i)
                if (! h.out[i].on) CHECK (h.out[i + 1].on && std::fabs (h.out[i + 1].beat - h.out[i].beat) < 1e-9, "Gate 100: notes meet end to end");
            CHECK (h.problems == 0 && h.badOffset == 0, "swing: %d problems, %d offsets", h.problems, h.badOffset);
        }
    // no swing at 1/8T: exactly as without
    { Host a, b; a.p.rate = b.p.rate = wl::kTripletEighths; b.p.swing = 75; a.playTo (30.0); b.playTo (30.0);
      CHECK (a.out.size() == b.out.size() && std::equal (a.out.begin(), a.out.end(), b.out.begin(), [] (const Ev& x, const Ev& y) { return x.beat == y.beat && x.pitch == y.pitch && x.on == y.on; }), "1/8T is not swung"); }
    // starting between a step's place on the grid and its swung place: it is played
    { Host h; everyStep (h.p); h.p.hold = true; h.p.swing = 60; h.ppq = 4.30; h.playTo (5.0);
      CHECK (! h.ons().empty() && std::fabs (h.ons()[0].beat - 4.40) < 1e-9, "start inside the delay: %f", h.ons().empty() ? -1.0 : h.ons()[0].beat); }
    // Swing moving all the time never loses or doubles a step: the same notes as without it
    std::mt19937 g (88);
    auto r = [&] (int a, int b) { return std::uniform_int_distribution<int> (a, b) (g); };
    long long same = 0;
    for (int run = 0; run < 400; ++run)
    {
        Host a, b;
        a.p.seed = b.p.seed = (uint32_t) r (1, 9999);
        a.p.rate = b.p.rate = r (0, 5);
        a.p.phraseRest = b.p.phraseRest = r (0, 3);
        while (b.ppq < 40.0)
        {
            if (r (0, 5) == 0) b.p.swing = r (0, 3) == 0 ? 0 : r (0, 75);
            b.run (r (1, 3000));
        }
        a.playTo (b.ppq);
        const auto x = a.ons(), y = b.ons();
        CHECK (y.size() <= x.size() && y.size() + 1 >= x.size(), "run %d: %d notes swung, %d straight", run, (int) y.size(), (int) x.size());
        for (size_t i = 0; i < std::min (x.size(), y.size()); ++i)
        {
            CHECK (x[i].pitch == y[i].pitch && x[i].velocity == y[i].velocity, "run %d: note %d differs", run, (int) i);
            CHECK (y[i].beat > x[i].beat - 1e-9 && y[i].beat < x[i].beat + 0.76 * wl::kRateBeats[a.p.rate] + 3000 * b.bpm / 60.0 / b.sr, "run %d: note %d out of place", run, (int) i);
            ++same;
        }
        CHECK (b.problems == 0 && b.badOffset == 0, "moving swing: %d problems, %d offsets", b.problems, b.badOffset);
    }
    CHECK (same > 10000, "enough (%lld)", same);
    // the cycle with Swing: as a straight run, however Logic cuts its blocks
    for (const bool split : { true, false })
        for (const int n : { 64, 480, 1024, 4096 })
            for (const int swing : { 33, 75 })
            {
                Host straight; straight.p.seed = 31; straight.p.swing = swing; straight.ppq = 4.0; straight.playTo (20.0, 480);
                Host h; h.p = straight.p; h.looping = true; h.loopStart = 4.0; h.loopEnd = 6.0; h.ppq = 4.0;
                const double pps = h.bpm / 60.0 / h.sr;
                for (int wraps = 0; wraps < 8;)
                {
                    int size = n;
                    if (split && h.ppq + n * pps > h.loopEnd) size = (int) std::llround ((h.loopEnd - h.ppq) / pps);
                    h.run (size);
                    if (h.ppq >= h.loopEnd - 1e-9) { h.ppq = h.loopStart + std::max (0.0, h.ppq - h.loopEnd); ++wraps; }
                }
                const auto x = straight.ons(), y = h.ons();
                CHECK (x.size() == y.size(), "swing %d block %d: %d notes cycled, %d straight", swing, n, (int) y.size(), (int) x.size());
                for (size_t i = 0; i < std::min (x.size(), y.size()); ++i) CHECK (x[i].pitch == y[i].pitch, "note %d", (int) i);
                CHECK (h.problems == 0 && h.badOffset == 0, "swung cycle");
            }
}

// ------------------------------------------------------------------------------------------------ Notes In

void testNotesIn()
{
    // Key Picks Melody: the same key and Seed, the same melody
    auto picked = [] (uint32_t seed, int key, double at)
    {
        Host h; h.p.seed = seed; h.playTo (at, 480);
        const size_t first = h.out.size();
        h.run (480, { cmd (Cmd::Type::PickKey, 0, key) });
        h.playTo (at + 24.0, 480);
        CHECK (h.engine.status().pickedKey == key && h.problems == 0, "picked");
        std::vector<int> v;
        for (size_t i = first; i < h.out.size() && v.size() < 60; ++i) if (h.out[i].on) v.push_back (h.out[i].pitch * 1000 + h.out[i].velocity);
        return v;
    };
    for (int key = 0; key < 128; ++key)
    {
        const auto a = picked (77, key, 4.0);
        CHECK (a.size() > 30 && picked (77, key, 11.0) == a, "key %d: the same melody wherever it is pressed", key);
        CHECK (picked (78, key, 4.0) != a, "key %d: another Seed, another melody", key);
        CHECK (picked (77, (key + 12) % 128, 4.0) != a, "key %d: the octave counts", key);
    }
    // Sets Root: from the next step, until the control is moved
    Host h; h.playTo (4.0, 480);
    const size_t first = h.out.size();
    h.run (480, { cmd (Cmd::Type::Root, 0, 62) });
    CHECK (h.engine.takeRootRequest() == 2 && h.engine.takeRootRequest() == -1, "the root asked for");
    h.playTo (20.0, 480);
    auto inD = [] (int pitch) { const int d = (pitch + 10) % 12; return d == 0 || d == 2 || d == 4 || d == 5 || d == 7 || d == 9 || d == 11; };
    for (size_t i = first; i < h.out.size(); ++i) if (h.out[i].on) CHECK (inD (h.out[i].pitch), "%d is not in D major", h.out[i].pitch);
    h.engine.releasePlayedRoot(); h.p.root = 1;
    const size_t second = h.out.size();
    h.playTo (32.0, 480);
    int outside = 0;
    for (size_t i = second; i < h.out.size(); ++i) if (h.out[i].on) outside += inD (h.out[i].pitch) ? 0 : 1;
    CHECK (outside > 3 && h.problems == 0, "the control decides again (%d, %d)", outside, h.problems);
}

// Passes Through: a pitch is never the player's and the melody's at once, and keys are passed on in order.
struct Keyboard : Host
{
    uint16_t held[128] {};
    std::vector<Cmd> pending;
    int clashes = 0, keysPassed = 0;
    void through (int offset, int ref) override
    {
        Host::through (offset, ref);
        const Cmd& c = pending[(size_t) ref];
        const unsigned bit = 1u << c.channel;
        if (c.type == Cmd::Type::KeyDown) { if (on[c.value]) ++clashes; held[c.value] = (uint16_t) (held[c.value] | bit); }
        else                              held[c.value] = (uint16_t) (held[c.value] & ~bit);
        ++keysPassed;
    }
    void note (int offset, double beat, bool isOn, int pitch, int velocity) override
    {
        if (isOn && held[pitch] != 0) ++clashes;
        Host::note (offset, beat, isOn, pitch, velocity);
    }
};

void testPassesThrough()
{
    std::mt19937 g (404);
    auto r = [&] (int a, int b) { return std::uniform_int_distribution<int> (a, b) (g); };
    long long keys = 0;
    for (int run = 0; run < 400; ++run)
    {
        Keyboard h;
        h.p.seed = (uint32_t) r (1, 9999); h.p.octaveRange = 1; h.p.gate = 100;
        int sent = 0;
        for (int i = 0; i < 300; ++i)
        {
            if (r (0, 40) == 0) h.playing = ! h.playing;
            if (r (0, 20) == 0) h.p.swing = r (0, 75);
            if (r (0, 30) == 0) h.p.hold = ! h.p.hold;
            const int n = r (1, 2000);
            h.pending.clear();
            std::vector<int> offsets;
            for (int j = r (0, 8); j < 3; ++j) offsets.push_back (r (0, n - 1));
            std::sort (offsets.begin(), offsets.end());
            for (int at : offsets)
                h.pending.push_back (cmd (r (0, 1) ? Cmd::Type::KeyDown : Cmd::Type::KeyUp, at, 36 + r (0, 14), r (0, 1), (int) h.pending.size()));
            sent += (int) h.pending.size();
            h.run (n, h.pending);
        }
        CHECK (h.clashes == 0, "run %d: %d times a pitch was both the player's and the melody's", run, h.clashes);
        CHECK (h.keysPassed == sent, "run %d: %d of %d keys passed on", run, h.keysPassed, sent);
        h.playing = false; h.pending.clear(); h.run (64);
        CHECK (h.sounding() == 0 && h.problems == 0 && h.badOffset == 0, "run %d: %d sounding, %d problems, %d offsets", run, h.sounding(), h.problems, h.badOffset);
        keys += sent;
    }
    CHECK (keys > 50000, "enough keys (%lld)", keys);
}

void extrasFuzz()
{
    std::mt19937 g (999);
    auto r = [&] (int a, int b) { return std::uniform_int_distribution<int> (a, b) (g); };
    long long ons = 0;
    for (int run = 0; run < 1000; ++run)
    {
        Host h;
        h.sr = r (0, 1) ? 44100.0 : 96000.0; h.bpm = r (40, 240);
        for (int i = 0; i < 400; ++i)
        {
            if (r (0, 7) == 0)
            {
                wl::Params& p = h.p;
                p.root = r (0, 11); p.scale = r (0, 27); p.octaveRange = r (1, 3); p.rate = r (0, 5); p.phraseRest = r (0, 8);
                p.motifProb = r (0, 100); p.gate = r (10, 100); p.hold = r (0, 2) == 0; p.motifMemory = r (1, 8); p.accent = r (0, 100); p.swing = r (0, 75);
                if (r (0, 8) == 0) p.seed = (uint32_t) r (1, 9999);
                p.fromSeed = r (0, 1) != 0;
            }
            if (r (0, 30) == 0) h.playing = ! h.playing;
            if (r (0, 30) == 0) h.ppq = r (-8, 64) * 0.25 + (r (0, 1) ? 0.0 : r (0, 999) / 1000.0);
            if (r (0, 60) == 0) { h.looping = ! h.looping; h.loopStart = r (0, 8); h.loopEnd = h.loopStart + r (1, 8) * 0.5; }
            if (r (0, 50) == 0) h.engine.reset();
            if (r (0, 90) == 0) h.engine.releasePlayedRoot();
            if (r (0, 90) == 0) { wl::Phrase p; p.size = r (0, 16); for (int j = 0; j < p.size; ++j) p.note[j] = { r (0, 35), r (1, 4) }; h.engine.restoreHeld (p, r (0, 8)); }
            if (r (0, 60) == 0) h.engine.trackKey (r (0, 15), r (0, 127), r (0, 1) != 0);
            const int n = r (0, 20) == 0 ? r (0, 1) : r (2, 4096);
            std::vector<Cmd> c;
            if (r (0, 10) == 0) c.push_back (cmd ((Cmd::Type) r (0, 5), r (0, std::max (0, n - 1)), r (0, 127), r (0, 15), 0));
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
        CHECK (h.sounding() == 0 && h.problems == 0 && h.badOffset == 0, "run %d: %d sounding, %d problems, %d offsets", run, h.sounding(), h.problems, h.badOffset);
        ons += (long long) h.ons().size();
    }
    std::printf ("stuck-note fuzz with the extras: 400,000 blocks, %lld notes started, every one ended once\n", ons);
    CHECK (ons > 30000, "the fuzz played enough (%lld)", ons);
}
}

void testExtras()
{
    testFrozen();
    testHold();
    testMemory();
    testAccent();
    testSwing();
    testNotesIn();
    testPassesThrough();
    extrasFuzz();
}
