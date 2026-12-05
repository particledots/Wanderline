// Every control of Wanderline, as Logic sees it.
//
// IMPORTANT: these ids, their order, ranges and menu lists were fixed in the first build (0.1.0) and must never change.
// Saved projects and automation refer to them. The first 17 are the script's, in its order and with its names. Controls
// for milestone 2 are already here (stored, and shown dimmed on the panel).
// If something must be added one day, add it at the END with ParameterID version 2.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "wl/Engine.h"

namespace WlParams
{
    // the script's controls
    inline constexpr const char* reseed           = "reseed";
    inline constexpr const char* root             = "root";
    inline constexpr const char* scale            = "scale";
    inline constexpr const char* baseOctave       = "baseOctave";
    inline constexpr const char* octaveRange      = "octaveRange";
    inline constexpr const char* rate             = "rate";
    inline constexpr const char* stability        = "stability";
    inline constexpr const char* lengthMin        = "phraseMin";
    inline constexpr const char* lengthMax        = "phraseMax";
    inline constexpr const char* cadencePull      = "cadencePull";
    inline constexpr const char* phraseRest       = "phraseRest";
    inline constexpr const char* motifProb        = "motifProb";
    inline constexpr const char* motifVariation   = "motifVariation";
    inline constexpr const char* lengthVariety    = "lengthVariety";
    inline constexpr const char* velocityBase     = "velocityBase";
    inline constexpr const char* velocityVariance = "velocityVariance";
    inline constexpr const char* gate             = "gate";
    // the plugin's own
    inline constexpr const char* seed             = "seed";
    inline constexpr const char* onPlay           = "onPlay";          // From Seed / Carry On
    // milestone 2
    inline constexpr const char* notesIn          = "notesIn";
    inline constexpr const char* hold             = "holdPhrase";
    inline constexpr const char* motifMemory      = "motifMemory";
    inline constexpr const char* accent           = "accent";
    inline constexpr const char* swing            = "swing";

    inline constexpr int kNumControls = 24;
    inline constexpr int kMaxSeed = 9999;

    juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

    // The current values, for the engine. (Milestone 2's controls are stored but do nothing yet.)
    class Reader
    {
    public:
        explicit Reader (juce::AudioProcessorValueTreeState&);
        wl::Params read() const;
    private:
        std::atomic<float>* v[19] {};
    };
}
