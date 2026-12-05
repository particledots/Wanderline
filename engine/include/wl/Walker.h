// The melody: your Markov Melodic Generator v2, line for line, in plain C++ (no plugin code).
// Every random choice is drawn in the same order as in the script, so with the same random numbers the same notes come out
// (checked on every push by tools/parity/compare.js, which runs the script itself).
//
// One change from the script (approved 2026-12-05): a queued note that is outside the current range (the Scale or
// Octave Range was made smaller in the middle of a phrase) is folded back into the range instead of jumping far up.

#pragma once

#include <cstdint>

namespace wl
{
    inline constexpr int kNumScales = 28;
    inline constexpr int kNumRates = 6;
    inline constexpr int kMaxPhrase = 16;
    inline constexpr int kMaxMemory = 8;             // Motif Memory: how many finished phrases can come back
    inline constexpr int kTripletEighths = 2;        // the Rate (1/8T) at which Swing does nothing
    enum NotesIn { kReseeds = 0, kSetsRoot, kPassesThrough, kKeyPicks };

    struct Scale { int size; int semis[12]; };
    extern const Scale kScales[kNumScales];
    extern const char* const kScaleNames[kNumScales];
    extern const char* const kRootNames[12];
    extern const char* const kRateNames[kNumRates];
    extern const double kRateBeats[kNumRates];       // one step, in quarter notes

    // The script's controls, in its order and with its defaults, plus Seed, On Play and the five extras of 0.2.0.
    // (At their defaults the extras change nothing: checked against the frozen 0.1.0 engine.)
    struct Params
    {
        int root = 0, scale = 0, baseOctave = 3, octaveRange = 2, rate = 3, stability = 60;
        int lengthMin = 4, lengthMax = 8, cadencePull = 70, phraseRest = 2, motifProb = 50, motifVariation = 25;
        int lengthVariety = 40, velocityBase = 90, velocityVariance = 20, gate = 80;
        uint32_t seed = 1;
        bool fromSeed = true;                        // On Play: From Seed (true) or Carry On (false, as the script)
        int notesIn = kReseeds;                      // what a key does (the plugin layer turns keys into commands)
        bool hold = false;                           // repeat the current phrase
        int motifMemory = 1, accent = 0, swing = 0;
    };
    Params clamped (const Params& p);                // every value forced into its control's range

    // The seeded random numbers (mulberry32). The parity check gives the script exactly the same ones.
    struct Random
    {
        uint32_t state = 1;
        double next();                               // 0 <= x < 1
    };

    struct PhraseNote { int degree = 0, ticks = 1; };
    struct Phrase
    {
        PhraseNote note[kMaxPhrase];
        int size = 0;
    };

    struct Played { int pitch = 0, velocity = 0, ticks = 1, degree = 0; };
    uint32_t keySeed (uint32_t seed, int key);       // Key Picks Melody: the random numbers of this key under this Seed

    int reflectDegree (int degree, int range);
    int degreeToNote (int degree, const Scale& scale, int root, int baseOctave);

    class Walker
    {
    public:
        void restart (uint32_t seed);                // as a freshly loaded script, with these random numbers
        void reseed (const Params& p);               // Reseed Walk, or a note played into the plugin
        bool step (const Params& p, Played& out);    // one grid step; true if a note starts on it

        // For the panel: the phrase being played.
        const Phrase& phrase() const        { return current; }
        int  phraseIndex() const            { return played - 1; }    // the note last started (-1: none yet)
        bool phraseReused() const           { return reused; }
        int  phraseBack() const             { return back; }         // reused from this many phrases ago (0: a new one)
        void adopt (const Phrase& p, int fromBack);  // play this phrase next, from its first note (a held phrase coming back)

    private:
        enum class Mode { Ready, Holding, Resting };
        Random random;
        int currentDegree = 0;
        bool degreeInitialised = false;
        Mode mode = Mode::Ready;
        int ticksRemaining = 0, pendingRestTicks = 0;
        bool phraseJustEnded = false;
        Phrase current;                              // the script's currentPhraseBuffer
        int played = 0;                              // how many of its notes have started (the rest are the queue)
        bool queueEmpty = true;
        Phrase memory[kMaxMemory];                   // finished phrases, newest first (memory[0] is the script's lastMotif)
        int remembered = 0;
        bool reused = false;
        int back = 0;

        int  pickStep (int stabilityPct);
        int  pickDuration (int varietyPct);
        int  randomInt (int a, int b);
        void generateFresh (const Params& p, const Scale& s, Phrase& out);
        void varyMotif (const Params& p, const Scale& s, const Phrase& motif, Phrase& out);
        void trigger (const Params& p, Played& out);
    };
}
