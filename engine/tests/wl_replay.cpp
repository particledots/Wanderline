// Feeds a scenario to the engine and prints every note it sends. tools/parity/compare.js writes the scenario, runs the
// script on the same one and compares.
//   input lines:  B playing ppq bpm sampleRate numSamples looping loopStart loopEnd reseeds  root scale baseOctave octaveRange rate
//                 stability lengthMin lengthMax cadencePull phraseRest motifProb motifVariation lengthVariety velocityBase
//                 velocityVariance gate seed fromSeed
//                 E                 (end of one scenario: a new engine for the next)
//   output lines: block beat on pitch velocity offset        and  E at the end of each scenario
#include "wl/Engine.h"

#include <cstdio>
#include <vector>

namespace
{
    struct Print final : wl::Sink
    {
        long block = 0;
        void note (int offset, double beat, bool on, int pitch, int velocity) override
        {
            std::printf ("%ld %.12f %d %d %d %d\n", block, beat, on ? 1 : 0, pitch, velocity, offset);
        }
    };
}

int main()
{
    wl::Engine engine;
    Print sink;
    char tag[4];
    while (std::scanf ("%3s", tag) == 1)
    {
        if (tag[0] == 'E') { std::printf ("E\n"); engine = wl::Engine(); sink.block = 0; continue; }
        wl::Block b; wl::Params p;
        int playing, looping, reseeds, fromSeed; unsigned seed;
        const int n = std::scanf ("%d %lf %lf %lf %d %d %lf %lf %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %d %u %d",
            &playing, &b.ppq, &b.bpm, &b.sampleRate, &b.numSamples, &looping, &b.loopStart, &b.loopEnd, &reseeds,
            &p.root, &p.scale, &p.baseOctave, &p.octaveRange, &p.rate, &p.stability, &p.lengthMin, &p.lengthMax, &p.cadencePull,
            &p.phraseRest, &p.motifProb, &p.motifVariation, &p.lengthVariety, &p.velocityBase, &p.velocityVariance, &p.gate,
            &seed, &fromSeed);
        if (n != 27) { std::fprintf (stderr, "bad scenario line (%d fields)\n", n); return 1; }
        b.playing = playing != 0; b.havePosition = true; b.looping = looping != 0;
        p.seed = seed; p.fromSeed = fromSeed != 0;
        std::vector<wl::Command> c ((size_t) reseeds);
        engine.process (p, b, c.data(), reseeds, sink);
        ++sink.block;
    }
    return 0;
}
