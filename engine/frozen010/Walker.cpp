// FROZEN: the 0.1.0 engine (commit 219cba8), only the namespace renamed. Never edit: the tests compare newer engines with it.
#include "wl010/Walker.h"

#include <algorithm>
#include <cmath>

namespace wl010
{
const Scale kScales[kNumScales] = {
    { 7, { 0,2,4,5,7,9,11 } },  { 7, { 0,2,3,5,7,9,10 } },  { 7, { 0,1,3,5,7,8,10 } },  { 7, { 0,2,4,6,7,9,11 } },
    { 7, { 0,2,4,5,7,9,10 } },  { 7, { 0,2,3,5,7,8,10 } },  { 7, { 0,1,3,5,6,8,10 } },
    { 7, { 0,2,3,5,7,8,11 } },  { 7, { 0,2,3,5,7,9,11 } },  { 7, { 0,2,4,5,7,8,11 } },  { 7, { 0,2,3,6,7,8,11 } },
    { 7, { 0,1,4,5,7,8,10 } },  { 7, { 0,1,4,5,7,8,11 } },  { 7, { 0,1,3,5,7,8,11 } },  { 7, { 0,1,3,5,7,9,11 } },
    { 7, { 0,1,4,6,8,10,11 } },
    { 5, { 0,2,4,7,9 } },       { 5, { 0,3,5,7,10 } },      { 6, { 0,3,5,6,7,10 } },    { 5, { 0,2,3,7,8 } },
    { 5, { 0,1,5,7,10 } },      { 5, { 0,2,3,7,9 } },       { 5, { 0,1,5,6,10 } },
    { 6, { 0,2,4,6,8,10 } },    { 8, { 0,2,3,5,6,8,9,11 } }, { 8, { 0,1,3,4,6,7,9,10 } },
    { 6, { 0,2,4,6,9,10 } },    { 12, { 0,1,2,3,4,5,6,7,8,9,10,11 } } };

const char* const kScaleNames[kNumScales] = {
    "Major (Ionian)", "Dorian", "Phrygian", "Lydian", "Mixolydian", "Aeolian (Natural Minor)", "Locrian",
    "Harmonic Minor", "Melodic Minor", "Harmonic Major", "Hungarian Minor", "Phrygian Dominant", "Double Harmonic (Byzantine)",
    "Neapolitan Minor", "Neapolitan Major", "Enigmatic",
    "Major Pentatonic", "Minor Pentatonic", "Blues", "Hirajoshi", "In Sen", "Kumoi", "Iwato",
    "Whole Tone", "Octatonic (Whole-Half)", "Octatonic (Half-Whole)", "Prometheus", "Chromatic" };

const char* const kRootNames[12] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
const char* const kRateNames[kNumRates] = { "1/4", "1/8", "1/8T", "1/16", "1/16T", "1/32" };
const double kRateBeats[kNumRates] = { 1.0, 0.5, 1.0 / 3.0, 0.25, 1.0 / 6.0, 0.125 };

Params clamped (const Params& in)
{
    Params p = in;
    auto c = [] (int& v, int lo, int hi) { v = std::min (hi, std::max (lo, v)); };
    c (p.root, 0, 11); c (p.scale, 0, kNumScales - 1); c (p.baseOctave, 1, 6); c (p.octaveRange, 1, 3); c (p.rate, 0, kNumRates - 1);
    c (p.stability, 0, 100); c (p.lengthMin, 2, 12); c (p.lengthMax, 2, 16); c (p.cadencePull, 0, 100); c (p.phraseRest, 0, 8);
    c (p.motifProb, 0, 100); c (p.motifVariation, 0, 100); c (p.lengthVariety, 0, 100); c (p.velocityBase, 1, 127);
    c (p.velocityVariance, 0, 60); c (p.gate, 10, 100);
    return p;
}

double Random::next()
{
    state += 0x6D2B79F5u;
    uint32_t t = state;
    t = (t ^ (t >> 15)) * (t | 1u);
    t ^= t + (t ^ (t >> 7)) * (t | 61u);
    return (double) (t ^ (t >> 14)) / 4294967296.0;
}

// JavaScript's Math.round: halves go up (also for negative numbers).
static double jsRound (double x)
{
    const double f = std::floor (x);
    return x - f >= 0.5 ? f + 1.0 : f;
}

int reflectDegree (int degree, int range)
{
    if (range <= 0) return 0;
    int d = degree, guard = 0;
    while ((d < 0 || d >= range) && guard < 20)
    {
        if (d < 0) d = -d;
        if (d >= range) d = (range - 1) - (d - (range - 1));
        ++guard;
    }
    return std::max (0, std::min (range - 1, d));
}

int degreeToNote (int degree, const Scale& s, int root, int baseOctave)
{
    const int octave = (int) std::floor ((double) degree / (double) s.size);
    const int index = ((degree % s.size) + s.size) % s.size;
    const int note = root + s.semis[index] + 12 * (baseOctave + octave);
    return std::max (0, std::min (127, note));
}

void Walker::restart (uint32_t seed)
{
    *this = Walker();
    random.state = seed;
}

void Walker::reseed (const Params& p)
{
    const int range = kScales[p.scale].size * p.octaveRange;
    currentDegree = (int) std::floor (random.next() * range);
    degreeInitialised = true;
    current.size = 0; played = 0; queueEmpty = true;
    lastMotif.size = 0;
    reused = false;
    mode = Mode::Ready;
    ticksRemaining = 0;
    phraseJustEnded = false;
}

int Walker::pickStep (int stabilityPct)
{
    const double s = stabilityPct / 100.0;
    const double w1 = 0.50 + 0.40 * s;
    const double w2 = 0.30 - 0.15 * s;
    const double w3 = 0.20 - 0.15 * s;
    const double total = w1 + w2 + w3;
    const double r = random.next() * total;
    const int magnitude = r < w1 ? 1 : (r < w1 + w2 ? 2 : 3);
    const int direction = random.next() < 0.5 ? -1 : 1;
    return magnitude * direction;
}

int Walker::pickDuration (int varietyPct)
{
    const double v = varietyPct / 100.0;
    const double w1 = 1.0, w2 = v * 0.7, w3 = v * 0.4, w4 = v * 0.2;
    const double total = w1 + w2 + w3 + w4;
    double r = random.next() * total;
    if (r < w1) return 1;
    r -= w1; if (r < w2) return 2;
    r -= w2; if (r < w3) return 3;
    return 4;
}

int Walker::randomInt (int a, int b)
{
    const int lo = std::min (a, b), hi = std::max (a, b);
    return (int) std::floor (random.next() * (hi - lo + 1)) + lo;
}

void Walker::generateFresh (const Params& p, const Scale& s, Phrase& out)
{
    const int len = s.size, range = len * p.octaveRange;
    if (! degreeInitialised)
    {
        currentDegree = range / 2;
        degreeInitialised = true;
    }
    const int phraseLength = std::min (kMaxPhrase, randomInt (p.lengthMin, p.lengthMax));
    const int cadenceNotes = std::min (2, phraseLength);
    int degree = currentDegree;
    for (int i = 0; i < phraseLength; ++i)
    {
        const bool inCadence = i >= phraseLength - cadenceNotes;
        int step;
        if (inCadence && random.next() * 100.0 < p.cadencePull)
        {
            const int target = (int) jsRound ((double) degree / (double) len) * len;
            const int diff = target - degree;
            step = diff == 0 ? 0 : (diff > 0 ? std::min (diff, 2) : std::max (diff, -2));
        }
        else
            step = pickStep (p.stability);
        degree = reflectDegree (degree + step, range);
        out.note[i].degree = degree;
        out.note[i].ticks = pickDuration (p.lengthVariety);
    }
    out.size = phraseLength;
}

void Walker::varyMotif (const Params& p, const Scale& s, Phrase& out)
{
    const int len = s.size, range = len * p.octaveRange;
    const int offset = (int) jsRound ((double) (currentDegree - lastMotif.note[0].degree) / (double) len) * len;
    for (int i = 0; i < lastMotif.size; ++i)
    {
        int degree = lastMotif.note[i].degree + offset;
        int ticks = lastMotif.note[i].ticks;
        if (random.next() * 100.0 < p.motifVariation)       degree += pickStep (50);
        if (random.next() * 100.0 < p.motifVariation * 0.5) ticks = pickDuration (p.lengthVariety);
        out.note[i].degree = reflectDegree (degree, range);
        out.note[i].ticks = ticks;
    }
    out.size = lastMotif.size;
}

void Walker::trigger (const Params& p, Played& out)
{
    const Scale& s = kScales[p.scale];
    if (queueEmpty)
    {
        if (current.size > 0) lastMotif = current;
        const bool useMotif = lastMotif.size > 0 && random.next() * 100.0 < p.motifProb;
        Phrase next;
        if (useMotif) varyMotif (p, s, next);
        else          generateFresh (p, s, next);
        current = next;
        played = 0;
        queueEmpty = false;
        reused = useMotif;
    }
    const PhraseNote note = current.note[played++];
    queueEmpty = played >= current.size;

    const int range = s.size * p.octaveRange;
    currentDegree = (note.degree < 0 || note.degree >= range) ? reflectDegree (note.degree, range) : note.degree;   // approved fix

    out.degree = currentDegree;
    out.pitch = degreeToNote (currentDegree, s, p.root, p.baseOctave);
    const int velocity = (int) jsRound (p.velocityBase + (random.next() * 2.0 - 1.0) * p.velocityVariance);
    out.velocity = std::max (1, std::min (127, velocity));
    out.ticks = note.ticks;

    ticksRemaining = note.ticks;
    mode = Mode::Holding;
    if (queueEmpty)
    {
        const int jitter = random.next() < 0.3 ? 1 : 0;
        pendingRestTicks = std::max (0, p.phraseRest + jitter);
        phraseJustEnded = true;
    }
    else
        phraseJustEnded = false;
}

bool Walker::step (const Params& p, Played& out)
{
    if (mode == Mode::Holding || mode == Mode::Resting)
    {
        if (--ticksRemaining <= 0)
        {
            if (mode == Mode::Holding && phraseJustEnded)
            {
                mode = Mode::Resting;
                ticksRemaining = pendingRestTicks;
                phraseJustEnded = false;
                if (ticksRemaining <= 0) mode = Mode::Ready;
            }
            else
                mode = Mode::Ready;
        }
    }
    if (mode != Mode::Ready) return false;
    trigger (p, out);
    return true;
}
}
