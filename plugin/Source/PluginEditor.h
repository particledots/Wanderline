// The Wanderline panel, in the "gold sections" look of Anamnesis 0.3.1 (draft approved 2026-12-05). Laid out at
// 840 x 668 units and scaled to the window by the Zoom menu (75 to 200 %).
//
// Drawing is split so the panel stays light to draw:
//   - the fixed artwork (frames, titles, labels, knob arcs, flow lines) is a child component drawn once into a stored
//     picture (again only when the window opens or the zoom changes);
//   - 30 times a second only what has changed is redrawn: the live row, the lit cell of the scale strip (the strip itself
//     is a second stored picture) and the value texts.

#pragma once

#include "PluginProcessor.h"
#include "Controls.h"

// The live row: note name, the phrase as dots, new or reused.
class WlNowPlaying final : public juce::Component
{
public:
    static constexpr int X = 16, Y = 318, W = 808, H = 80;       // where it sits on the panel
    explicit WlNowPlaying (WanderlineAudioProcessor& p) : proc (p) { setInterceptsMouseClicks (false, false); }
    void paint (juce::Graphics&) override;
    bool refresh();                                              // true if something shown has changed
    static juce::String noteName (int pitch);                    // as Logic names notes (C3 = middle C)
    const WanderlineDisplay::Snapshot& snapshot() const { return snap; }
private:
    WanderlineAudioProcessor& proc;
    WanderlineDisplay::Snapshot snap;
};

// The scale strip: every note the walk can reach. The strip itself is a stored picture, drawn again only when Root,
// Scale, Base Octave or Range change; the note now sounding is a one-cell light on top of it.
class WlStrip final : public juce::Component
{
public:
    static constexpr int X = 16, Y = 402, W = 808, H = 70;
    explicit WlStrip (WanderlineAudioProcessor&);
    void paint (juce::Graphics&) override;
    void refresh (const WanderlineDisplay::Snapshot&);
    juce::Component& getLight() { return light; }
    const juce::Component& getLight() const { return light; }
    int litCell() const { return lit; }
private:
    struct Light final : public juce::Component
    {
        void paint (juce::Graphics&) override;
        juce::String name;
        float textSize = 11.0f;
    };
    WanderlineAudioProcessor& proc;
    Light light;
    int root = -1, scale = -1, base = -1, range = -1, lit = -1;
    juce::Rectangle<float> cell (int i) const;                   // in this component's coordinates
    juce::String cellName (int i) const;
    float cellTextSize() const;
    int cells() const;
};

class WanderlinePanel final : public juce::Component, private juce::Timer
{
public:
    static constexpr int W = WlStyle::panelW, H = WlStyle::panelH;
    explicit WanderlinePanel (WanderlineAudioProcessor&);
    ~WanderlinePanel() override;

    std::function<void (int)> onZoomChosen;
    juce::ComboBox& getZoomMenu() { return zoomMenu; }

    // For the check program.
    juce::Component& getBackdrop() { return backdrop; }
    WlNowPlaying& getNowPlaying() { return now; }
    WlStrip& getStrip() { return strip; }
    void setStored (bool on) { backdrop.setBufferedToImage (on); strip.setBufferedToImage (on); }
    juce::Array<juce::Rectangle<int>> liveAreas() const;        // live row, lit cell (if any), then the value texts
    static constexpr int kFirstValueArea = 2;                   // while a note is lit
    std::vector<juce::Component*> controls();                    // everything that takes the mouse
    std::vector<juce::ComboBox*> menus() { return { &zoomMenu, &rootMenu, &scaleMenu, &rateMenu, &notesMenu }; }
    WlButton& getNewButton() { return newSeed; }
    WlButton& getReseedButton() { return reseed; }
    WlSeedBox& getSeedBox() { return seed; }
    void refresh() { timerCallback(); }
    bool isIdle (const juce::String& paramId) const;             // a knob that does nothing at the moment (dimmed)

private:
    struct Backdrop : public juce::Component
    {
        explicit Backdrop (WanderlinePanel& p) : owner (p) {}
        void paint (juce::Graphics& g) override { owner.paintBackdrop (g, *this); }
        WanderlinePanel& owner;
    };

    WanderlineAudioProcessor& proc;
    juce::AudioProcessorValueTreeState& apvts;
    WlLookAndFeel lnf;
    Backdrop backdrop { *this };
    WlNowPlaying now;
    WlStrip strip;
    WlSeedBox seed;
    WlButton newSeed { "NEW" }, reseed { "RESEED WALK" };
    juce::ComboBox zoomMenu, rootMenu, scaleMenu, rateMenu, notesMenu;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment>> menuAttachments;
    std::vector<std::unique_ptr<WlKnob>> knobs;
    std::vector<std::unique_ptr<WlValue>> values;
    std::unique_ptr<WlLamps> onPlay, hold;
    std::unique_ptr<juce::ParameterAttachment> reseedAttachment;

    void timerCallback() override;
    void paintBackdrop (juce::Graphics&, const juce::Component&);
    void menu (juce::ComboBox&, const char* id, juce::Rectangle<int>);
};

class WanderlineAudioProcessorEditor final : public juce::AudioProcessorEditor
{
public:
    explicit WanderlineAudioProcessorEditor (WanderlineAudioProcessor&);
    void paint (juce::Graphics&) override;
    void resized() override;
    WanderlinePanel& getPanel() { return panel; }
    void applyZoom (int index);
private:
    WanderlineAudioProcessor& proc;
    WanderlinePanel panel;
};
