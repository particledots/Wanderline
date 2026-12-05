// FROZEN: the 0.1.0 engine (commit 219cba8), only the namespace renamed. Never edit: the tests compare newer engines with it.
// The engine: the melody (Walker) locked to Logic's transport, and the note keeper that makes stuck notes impossible.
// Plain C++, no plugin code, no memory allocation while running.
//
// Rules:
//  - The grid is the song position: a step starts on every multiple of the Rate, counted from bar 1 beat 1.
//    (Approved fixes: the step at the very start of playback or of a cycle is played; changing Rate stays on the grid.)
//  - Every note sent is remembered with the beat it is due to end. Its note-off is sent from that record, in the block where
//    it falls due. The same pitch asked for while still sounding is ended first.
//  - Transport stop, a jump, a cycle wrap, reset, bypass and All Notes Off end every sounding note at once.
//  - A control changed while a note sounds: the note ends when it was already due; the change applies from the next step.
//  - On Play = From Seed: pressing Play starts the melody again from the Seed. Carry On: it continues, like the script.
//  - Changing the Seed starts the melody again from the new Seed at the next step.

#pragma once

#include "wl010/Walker.h"

namespace wl010
{
    inline constexpr double kJumpTolerance = 0.02;      // quarter notes: a bigger surprise in the song position is a jump
    inline constexpr double kStartTolerance = 0.001;    // quarter notes: a step this far before the start is still played
    inline constexpr double kReseedTolerance = 0.002;   // quarter notes: a reseeding note this close after a step still counts for it

    struct Block
    {
        bool playing = false, havePosition = false;
        double ppq = 0.0;                    // song position of the block's first sample, in quarter notes (bar 1 beat 1 = 0)
        double bpm = 120.0, sampleRate = 44100.0;
        int numSamples = 0;
        bool looping = false;
        double loopStart = 0.0, loopEnd = 0.0;
    };

    // Things that arrive inside a block, in time order.
    struct Command
    {
        enum class Type { Reseed, AllOff };
        Type type = Type::Reseed;
        int offset = 0;
    };

    struct Sink
    {
        virtual ~Sink() = default;
        virtual void note (int offset, double beat, bool on, int pitch, int velocity) = 0;
    };

    struct Status                            // what the panel shows
    {
        bool running = false;
        int pitch = -1;                      // the note last started since Play (-1: none)
        bool sounding = false;
        Phrase phrase;
        int phraseIndex = -1;
        bool reused = false;
    };

    class Engine
    {
    public:
        void process (const Params& params, const Block& block, const Command* commands, int numCommands, Sink& sink);
        void bypass (const Block& block, Sink& sink);     // call instead of process while bypassed
        void reset();                                     // the host reset the plugin: the next block ends every note
        Status status() const;
        int soundingCount() const;

    private:
        Walker walker;
        bool seeded = false;
        uint32_t appliedSeed = 0;
        bool wasRunning = false, allOffPending = false, resetSeen = false;
        double expectedPpq = 0.0, lastBoundary = 0.0;
        double loopOvershoot = -1.0;                      // >= 0: the last block reached the cycle end, by this much
        bool kept[128] {};
        double due[128] {};
        int lastPitch = -1;

        struct Timing { double ppq0, quartersPerSample; int last; };
        static int offsetOf (const Timing& t, double beat);
        void endAll (int offset, double beat, Sink& sink);
        void flush (double upTo, bool strictlyBefore, const Timing& t, Sink& sink);
        void play (const Played& n, double beat, double endBeat, const Timing& t, Sink& sink);
        void apply (const Command& c, const Params& p, const Timing& t, Sink& sink);
    };
}
