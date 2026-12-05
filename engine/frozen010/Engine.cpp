// FROZEN: the 0.1.0 engine (commit 219cba8), only the namespace renamed. Never edit: the tests compare newer engines with it.
#include "wl010/Engine.h"

#include <algorithm>
#include <cmath>

namespace wl010
{
int Engine::offsetOf (const Timing& t, double beat)
{
    if (t.quartersPerSample <= 0.0) return 0;
    const long o = std::lround ((beat - t.ppq0) / t.quartersPerSample);
    return (int) std::max (0L, std::min ((long) t.last, o));
}

void Engine::endAll (int offset, double beat, Sink& sink)
{
    for (int p = 0; p < 128; ++p)
        if (kept[p])
        {
            sink.note (offset, beat, false, p, 0);
            kept[p] = false;
        }
}

void Engine::flush (double upTo, bool strictlyBefore, const Timing& t, Sink& sink)
{
    for (;;)                                            // earliest first
    {
        int best = -1;
        for (int p = 0; p < 128; ++p)
            if (kept[p] && (strictlyBefore ? due[p] < upTo - 1e-9 : due[p] <= upTo + 1e-9) && (best < 0 || due[p] < due[best]))
                best = p;
        if (best < 0) return;
        const double beat = std::max (std::min (due[best], upTo), t.ppq0);
        sink.note (offsetOf (t, beat), beat, false, best, 0);
        kept[best] = false;
    }
}

void Engine::play (const Played& n, double beat, double endBeat, const Timing& t, Sink& sink)
{
    const double at = std::max (beat, t.ppq0);
    const int offset = offsetOf (t, at);
    if (kept[n.pitch]) sink.note (offset, at, false, n.pitch, 0);     // never two on at once
    sink.note (offset, at, true, n.pitch, n.velocity);
    kept[n.pitch] = true;
    due[n.pitch] = endBeat;
    lastPitch = n.pitch;
}

void Engine::apply (const Command& c, const Params& p, const Timing& t, Sink& sink)
{
    if (c.type == Command::Type::Reseed)
        walker.reseed (p);
    else
    {
        const int offset = std::max (0, std::min (t.last, c.offset));
        endAll (offset, t.ppq0 + offset * t.quartersPerSample, sink);
    }
}

void Engine::reset()
{
    allOffPending = true;
    resetSeen = true;
}

void Engine::bypass (const Block& block, Sink& sink)
{
    endAll (0, block.ppq, sink);
    allOffPending = false;
    if (! block.playing) wasRunning = false;
    expectedPpq = -1.0e12;                              // coming back: find the grid again (the melody is not restarted)
    loopOvershoot = -1.0;
}

void Engine::process (const Params& in, const Block& block, const Command* commands, int numCommands, Sink& sink)
{
    const Params p = clamped (in);
    const bool running = block.playing && block.havePosition && block.sampleRate > 0.0;
    const double bpm = block.bpm > 0.0 ? block.bpm : 120.0;
    const Timing t { block.ppq, running ? bpm / 60.0 / block.sampleRate : 0.0, std::max (0, block.numSamples - 1) };

    if (allOffPending)
    {
        endAll (0, block.ppq, sink);
        allOffPending = false;
    }
    if (! seeded || p.seed != appliedSeed)
    {
        walker.restart (p.seed);
        seeded = true;
        appliedSeed = p.seed;
        lastPitch = -1;
    }

    if (! running)
    {
        if (wasRunning) endAll (0, block.ppq, sink);
        wasRunning = false;
        loopOvershoot = -1.0;
        for (int i = 0; i < numCommands; ++i) apply (commands[i], p, t, sink);
        return;
    }
    if (block.numSamples <= 0)
    {
        for (int i = 0; i < numCommands; ++i) apply (commands[i], p, t, sink);
        return;
    }

    const double ppq0 = block.ppq, ppq1 = ppq0 + block.numSamples * t.quartersPerSample;
    const bool loopValid = block.looping && block.loopEnd > block.loopStart + kJumpTolerance;
    const bool jumped = wasRunning && std::fabs (ppq0 - expectedPpq) > kJumpTolerance;
    const bool wrapped = jumped && loopValid && loopOvershoot >= 0.0
                         && ppq0 >= block.loopStart - kJumpTolerance && ppq0 <= block.loopStart + loopOvershoot + kJumpTolerance;
    // Play was pressed: after a stop we saw, or (if Logic did not run the plugin while stopped) after a reset and a move.
    const bool starting = ! wasRunning || (resetSeen && jumped && ! wrapped);
    resetSeen = false;

    if (starting)
    {
        if (p.fromSeed) walker.restart (p.seed);
        lastPitch = -1;
    }
    if (starting || jumped) endAll (0, ppq0, sink);

    const double stepLength = kRateBeats[p.rate];
    long long k;
    if (starting || jumped)
    {
        const double from = wrapped ? block.loopStart : ppq0;
        k = (long long) std::ceil ((from - kStartTolerance) / stepLength);
        lastBoundary = (double) (k - 1) * stepLength;
    }
    else
        k = std::max ((long long) std::ceil ((ppq0 - kJumpTolerance) / stepLength),
                      (long long) std::floor ((lastBoundary + 1e-7) / stepLength) + 1);
    wasRunning = true;

    // A block that runs over the cycle end: nothing at or after the end is played from here.
    const bool cut = loopValid && ppq0 < block.loopEnd - 1e-7 && ppq1 > block.loopEnd + 1e-7;
    const double limit = cut ? block.loopEnd : ppq1;

    int next = 0;
    // The commands up to a song position, each after the notes that end before it (so everything stays in time order).
    // A reseeding note may be a hair later than the step and still count for it.
    auto commandsUpTo = [&] (double upTo, double reseedSlack)
    {
        for (; next < numCommands; ++next)
        {
            const double at = ppq0 + commands[next].offset * t.quartersPerSample;
            const double slack = commands[next].type == Command::Type::Reseed ? reseedSlack : 0.0;
            if (at > upTo + slack + 1e-9) return;
            flush (std::min (at, upTo), true, t, sink);
            apply (commands[next], p, t, sink);
        }
    };
    for (; (double) k * stepLength < limit - 1e-7; ++k)
    {
        const double beat = (double) k * stepLength;
        commandsUpTo (beat, kReseedTolerance);
        flush (beat, false, t, sink);                                   // notes that end before this step
        Played n;
        if (walker.step (p, n))
            play (n, beat, beat + n.ticks * stepLength * (p.gate / 100.0), t, sink);
        lastBoundary = beat;
    }
    commandsUpTo (limit, 0.0);
    flush (limit, true, t, sink);                                       // notes that end inside this block
    if (cut) endAll (offsetOf (t, block.loopEnd), block.loopEnd, sink);
    while (next < numCommands) apply (commands[next++], p, t, sink);    // (past the cycle end: nothing is sounding)

    loopOvershoot = loopValid && ppq0 < block.loopEnd && ppq1 >= block.loopEnd - kJumpTolerance ? std::max (0.0, ppq1 - block.loopEnd) : -1.0;
    expectedPpq = ppq1;
}

int Engine::soundingCount() const
{
    int n = 0;
    for (bool k : kept) n += k ? 1 : 0;
    return n;
}

Status Engine::status() const
{
    Status s;
    s.running = wasRunning;
    s.pitch = lastPitch;
    s.sounding = lastPitch >= 0 && kept[lastPitch];
    s.phrase = walker.phrase();
    s.phraseIndex = walker.phraseIndex();
    s.reused = walker.phraseReused();
    return s;
}
}
