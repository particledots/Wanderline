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
//    A phrase held by Hold survives Stop and Play either way.
//  - Swing delays every second step (counted from the start of the song) by that share of a step; not at 1/8T. A note's
//    length is measured between swung positions. A delayed step that is waiting when Swing is turned down plays at once.
//  - Passes Through: a key held by the player owns its pitch. Pressing it ends the melody's note of that pitch first, and
//    the melody leaves the pitch out until the key is released.
//  - Changing the Seed starts the melody again from the new Seed at the next step.

#pragma once

#include "wl/Walker.h"

namespace wl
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
        // Root and PickKey: value is the key played. KeyDown and KeyUp (Passes Through): value is the key, channel its
        // MIDI channel (0 to 15), ref the plugin's number for the message, handed back through Sink::through.
        enum class Type { Reseed, AllOff, Root, PickKey, KeyDown, KeyUp };
        Type type = Type::Reseed;
        int offset = 0;
        int value = 0, channel = 0, ref = -1;
    };

    struct Sink
    {
        virtual ~Sink() = default;
        virtual void note (int offset, double beat, bool on, int pitch, int velocity) = 0;
        virtual void through (int /*offset*/, int /*ref*/) {}     // pass the player's own message on, here in the order
    };

    struct Status                            // what the panel shows
    {
        bool running = false;
        int pitch = -1;                      // the note last started since Play (-1: none)
        bool sounding = false;
        Phrase phrase;
        int phraseIndex = -1;
        bool reused = false;
        bool held = false;                   // Hold is repeating this phrase
        int back = 0;                        // reused from this many phrases ago (0: new)
        int pickedKey = -1;                  // Key Picks Melody: the key whose melody this is
    };

    class Engine
    {
    public:
        void process (const Params& params, const Block& block, const Command* commands, int numCommands, Sink& sink);
        void bypass (const Block& block, Sink& sink);     // call instead of process while bypassed
        void reset();                                     // the host reset the plugin: the next block ends every note
        void trackKey (int channel, int key, bool down);  // a key that passed while bypassed: still the player's
        int  takeRootRequest();                           // Sets Root: the root a key asked for (-1: none), for the control
        void releasePlayedRoot()    { playedRoot = -1; }  // the Root control was moved: it decides again
        bool heldPhrase (Phrase& out, int& back) const;   // the phrase Hold is keeping, to be saved with the project
        void restoreHeld (const Phrase& p, int back);     // from a loaded project (size 0: it had none)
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
        uint16_t keys[128] {};                            // channels on which the player holds each pitch
        int playedRoot = -1, rootRequest = -1, pickedKey = -1;
        bool holding = false;                             // Hold is on and there is a phrase to keep
        bool restorePending = false;
        Phrase restored;
        int restoredBack = 0;
        long long waiting = 0;                            // a step Swing has delayed past the last block
        int waitingRate = -1;                             // its Rate (-1: no step waiting)

        struct Timing { double ppq0, quartersPerSample; int last; };
        static int offsetOf (const Timing& t, double beat);
        void endAll (int offset, double beat, Sink& sink);
        void flush (double upTo, bool strictlyBefore, const Timing& t, Sink& sink);
        void play (const Played& n, double beat, double endBeat, const Timing& t, Sink& sink);
        void apply (const Command& c, Params& p, const Timing& t, Sink& sink);
        void run (Params& p, const Block& block, const Command* commands, int numCommands, Sink& sink);
        void forgetKeys();
    };
}
