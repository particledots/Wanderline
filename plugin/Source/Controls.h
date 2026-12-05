// The panel's own controls: knobs, lamp lists, buttons, the Seed box and the look of menus.

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "Style.h"
#include <vector>

// Every text the panel writes goes through say(), so the check program can prove that every text fits and none touches
// another: while a TextLog is open, each one is noted with the box it covers (in its component's coordinates).
struct TextLog
{
    struct Entry { const juce::Component* owner; juce::String text; juce::Rectangle<float> box; };
    static std::vector<Entry>*& open() { static std::vector<Entry>* log = nullptr; return log; }
};
void say (juce::Graphics&, const juce::Component& owner, const juce::String&, float x, float y, juce::Colour, float size,
          float spacing = 0.0f, juce::Justification = juce::Justification::centred, bool title = false);

class WlLookAndFeel : public juce::LookAndFeel_V4
{
public:
    WlLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos, float start, float end, juce::Slider&) override;
    void drawComboBox (juce::Graphics&, int w, int h, bool down, int bx, int by, int bw, int bh, juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override { return comboFont(); }
    juce::Font getPopupMenuFont() override { return WlStyle::font (13.0f); }
    // The closed menu's text: its font, and the room it has inside a menu of this width (panel units).
    static juce::Font comboFont() { return WlStyle::font (11.0f, false, 0.6f); }
    static float comboRoom (int boxWidth) { return (float) boxWidth - 14.0f - 10.0f; }
    // The closed menu shows the full name where it fits, otherwise without its bracket; the open list keeps the full names.
    static juce::String shownName (const juce::String&, int boxWidth);
};

// A knob bound to one parameter: a black skirt with a cream cap and a dark pointer line. Its gold range arc is part of
// the panel's fixed artwork. The bounds are 62 x 62 units, so the whole ring can be grabbed.
class WlKnob : public juce::Slider
{
public:
    WlKnob (juce::AudioProcessorValueTreeState&, const char* paramId);
private:
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

// The text under a knob: the parameter's value. It repaints itself only when the text changes.
class WlValue : public juce::Component
{
public:
    explicit WlValue (juce::RangedAudioParameter& p) : param (p) { setInterceptsMouseClicks (false, false); refresh(); }
    void refresh() { const auto t = param.getCurrentValueAsText(); if (t != text) { text = t; repaint(); } }
    void paint (juce::Graphics&) override;
    juce::RangedAudioParameter& param;
private:
    juce::String text;
};

// A switch bound to one parameter: choices stacked with a lamp each, or one on/off lamp with its label.
class WlLamps : public juce::Component
{
public:
    enum class Kind { List, Option };
    WlLamps (juce::RangedAudioParameter&, juce::StringArray labels, Kind);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
private:
    juce::RangedAudioParameter& param;
    juce::StringArray labels;
    Kind kind;
    int selected = 0;
    juce::ParameterAttachment attachment;
};

// A gold pill button; lit blue while held.
class WlButton : public juce::Component
{
public:
    explicit WlButton (juce::String l) : label (std::move (l)) {}
    std::function<void()> onPress, onRelease;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
private:
    juce::String label;
    bool down = false;
};

// The Seed: drag up or down, or double-click and type a number.
class WlSeedBox : public juce::Component
{
public:
    explicit WlSeedBox (juce::RangedAudioParameter&);
    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void type (const juce::String&);          // what typing a number does (also used by the check)
private:
    juce::RangedAudioParameter& param;
    int value = 1, dragStart = 1;
    bool dragging = false;
    juce::TextEditor editor;
    juce::ParameterAttachment attachment;
};
