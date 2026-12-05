#include "Parameters.h"

namespace WlParams
{
namespace
{
    using Layout = juce::AudioProcessorValueTreeState::ParameterLayout;

    void addChoice (Layout& l, const char* id, const char* name, const juce::StringArray& items, int def)
    {
        l.add (std::make_unique<juce::AudioParameterChoice> (juce::ParameterID { id, 1 }, name, items, def));
    }
    void addBool (Layout& l, const char* id, const char* name)
    {
        l.add (std::make_unique<juce::AudioParameterBool> (juce::ParameterID { id, 1 }, name, false));
    }
    // one / many: the unit written after the number ("1 step", "2 steps")
    void addInt (Layout& l, const char* id, const char* name, int lo, int hi, int def, const char* one = "", const char* many = nullptr)
    {
        const juce::String a (one), b (many != nullptr ? many : one);
        l.add (std::make_unique<juce::AudioParameterInt> (
            juce::ParameterID { id, 1 }, name, lo, hi, def,
            juce::AudioParameterIntAttributes()
                .withStringFromValueFunction ([a, b] (int v, int) { return juce::String (v) + (v == 1 ? a : b); })
                .withValueFromStringFunction ([] (const juce::String& s) { return s.getIntValue(); })));
    }
    juce::StringArray fromArray (const char* const* names, int n)
    {
        juce::StringArray a;
        for (int i = 0; i < n; ++i) a.add (names[i]);
        return a;
    }
}

Layout createLayout()
{
    Layout l;
    const wl::Params d;
    addBool   (l, reseed,           "Reseed Walk");
    addChoice (l, root,             "Root",  fromArray (wl::kRootNames, 12), d.root);
    addChoice (l, scale,            "Scale", fromArray (wl::kScaleNames, wl::kNumScales), d.scale);
    addInt    (l, baseOctave,       "Base Octave", 1, 6, d.baseOctave);
    addInt    (l, octaveRange,      "Octave Range", 1, 3, d.octaveRange, " oct");
    addChoice (l, rate,             "Rate", fromArray (wl::kRateNames, wl::kNumRates), d.rate);
    addInt    (l, stability,        "Stability", 0, 100, d.stability);
    addInt    (l, lengthMin,        "Phrase Length Min", 2, 12, d.lengthMin, " notes");
    addInt    (l, lengthMax,        "Phrase Length Max", 2, 16, d.lengthMax, " notes");
    addInt    (l, cadencePull,      "Cadence Pull", 0, 100, d.cadencePull);
    addInt    (l, phraseRest,       "Phrase Rest (steps)", 0, 8, d.phraseRest, " step", " steps");
    addInt    (l, motifProb,        "Motif Probability", 0, 100, d.motifProb, "%");
    addInt    (l, motifVariation,   "Motif Variation", 0, 100, d.motifVariation);
    addInt    (l, lengthVariety,    "Note Length Variety", 0, 100, d.lengthVariety);
    addInt    (l, velocityBase,     "Velocity Base", 1, 127, d.velocityBase);
    addInt    (l, velocityVariance, "Velocity Variance", 0, 60, d.velocityVariance);
    addInt    (l, gate,             "Gate %", 10, 100, d.gate, "%");
    addInt    (l, seed,             "Seed", 1, kMaxSeed, 1);
    addChoice (l, onPlay,           "On Play", { "From Seed", "Carry On" }, 0);
    // Working from 0.2.0 (their defaults mean "as the script", so sounds made with 0.1.0 do not change)
    addChoice (l, notesIn,          "Notes In", { "Reseeds Walk", "Sets Root", "Passes Through", "Key Picks Melody" }, 0);
    addBool   (l, hold,             "Hold Phrase");
    addInt    (l, motifMemory,      "Motif Memory", 1, 8, 1, " phrase", " phrases");
    addInt    (l, accent,           "Accent", 0, 100, 0);
    addInt    (l, swing,            "Swing", 0, 75, 0, "%");
    return l;
}

Reader::Reader (juce::AudioProcessorValueTreeState& s)
{
    const char* ids[kNumControls] = { reseed, root, scale, baseOctave, octaveRange, rate, stability, lengthMin, lengthMax, cadencePull,
                                      phraseRest, motifProb, motifVariation, lengthVariety, velocityBase, velocityVariance, gate, seed, onPlay,
                                      notesIn, hold, motifMemory, accent, swing };
    for (int i = 0; i < kNumControls; ++i) { v[i] = s.getRawParameterValue (ids[i]); jassert (v[i] != nullptr); }
}

wl::Params Reader::read() const
{
    auto n = [this] (int i) { return juce::roundToInt (v[i]->load()); };
    wl::Params p;
    p.root = n (1); p.scale = n (2); p.baseOctave = n (3); p.octaveRange = n (4); p.rate = n (5); p.stability = n (6);
    p.lengthMin = n (7); p.lengthMax = n (8); p.cadencePull = n (9); p.phraseRest = n (10); p.motifProb = n (11);
    p.motifVariation = n (12); p.lengthVariety = n (13); p.velocityBase = n (14); p.velocityVariance = n (15); p.gate = n (16);
    p.seed = (uint32_t) n (17);
    p.fromSeed = n (18) == 0;
    p.notesIn = n (19); p.hold = n (20) != 0; p.motifMemory = n (21); p.accent = n (22); p.swing = n (23);
    return p;
}
}
