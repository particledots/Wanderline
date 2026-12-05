// The Wanderline plugin: an AU MIDI effect (type aumi) for Logic's MIDI FX slot. No audio.
// The wrapper hands the engine the transport, the control values and the incoming notes; the engine hands notes back.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Parameters.h"
#include "wl/Engine.h"
#include <atomic>

// What the panel shows (written by the audio thread, read by the panel).
struct WanderlineDisplay
{
    std::atomic<uint32_t> seq { 0 };   // odd while being written
    std::atomic<int> running { 0 }, pitch { -1 }, sounding { 0 }, size { 0 }, index { -1 }, reused { 0 };
    std::atomic<int> held { 0 }, back { 0 }, pickedKey { -1 };
    std::atomic<int> ticks[wl::kMaxPhrase] {};

    struct Snapshot
    {
        int running = 0, pitch = -1, sounding = 0, size = 0, index = -1, reused = 0, held = 0, back = 0, pickedKey = -1;
        int ticks[wl::kMaxPhrase] {};
        bool operator== (const Snapshot&) const;
    };
    void write (const wl::Status&);
    bool read (Snapshot&) const;       // false if it was being written (try again next frame)
};

class WanderlineAudioProcessor final : public juce::AudioProcessor,
                                       private juce::AudioProcessorValueTreeState::Listener,
                                       private juce::Timer
{
public:
    WanderlineAudioProcessor();
    ~WanderlineAudioProcessor() override;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    void reset() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlock (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<double>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return "Wanderline"; }
    bool acceptsMidi() const override  { return true; }
    bool producesMidi() const override { return true; }
    bool isMidiEffect() const override { return true; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getValueTreeState() { return apvts; }
    const WanderlineDisplay& getDisplay() const { return display; }
    int  soundingCount() const { return engine.soundingCount(); }     // for the check program

    // The window size, saved with the project (not a control).
    static constexpr int kZoomCount = 6;
    static constexpr int kZoomPercent[kZoomCount] = { 75, 100, 125, 150, 175, 200 };
    int  getZoom() const;
    void setZoom (int index);

    void newSeed();                    // the panel's NEW button: another random Seed
    void followPlayedRoot();           // Sets Root: moves the Root control to the key played (30 times a second)

private:
    juce::AudioProcessorValueTreeState apvts;
    WlParams::Reader reader;
    wl::Engine engine;                 // used by the audio thread only
    juce::MidiBuffer out;
    std::atomic<int> pendingReseeds { 0 };
    std::atomic<bool> reseedDown { false }, loading { false };
    bool swallowed[16][128] {};        // keys whose note-on the plugin kept: their note-off is kept too
    bool passed[16][128] {};           // keys the player was given to hear: their note-off passes too

    std::atomic<int> rootAsked { -1 }; // the root a key asked for, until the control has moved
    std::atomic<bool> rootTouched { false };           // someone else moved the Root control
    std::atomic<juce::Thread::ThreadID> following { nullptr };   // set while this plugin itself moves it

    // The phrase Hold is keeping: copied here by the audio thread, saved with the project.
    juce::SpinLock heldLock;
    wl::Phrase heldPhrase;
    int heldBack = 0;
    bool heldLoaded = false;           // a project brought one (or none): to be given to the engine
    WanderlineDisplay display;

    void process (juce::MidiBuffer& midi, int numSamples, bool bypassed);
    wl::Block transport (int numSamples);
    void parameterChanged (const juce::String& id, float value) override;
    void timerCallback() override { followPlayedRoot(); }

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (WanderlineAudioProcessor)
};
