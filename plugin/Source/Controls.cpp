#include "Controls.h"
#include <WlFontData.h>

using namespace WlStyle;

// ------------------------------------------------------------------------------------------------ fonts

namespace
{
    juce::Typeface::Ptr load (const char* data, int size)
    {
        return juce::Typeface::createSystemTypefaceFor (data, (size_t) size);
    }
    struct Faces
    {
        juce::Typeface::Ptr regular = load (WlFontData::SpaceGroteskRegular_ttf, WlFontData::SpaceGroteskRegular_ttfSize);
        juce::Typeface::Ptr medium  = load (WlFontData::SpaceGroteskMedium_ttf, WlFontData::SpaceGroteskMedium_ttfSize);
        juce::Typeface::Ptr title   = load (WlFontData::MarcellusRegular_ttf, WlFontData::MarcellusRegular_ttfSize);
    };
    Faces& faces() { static Faces f; return f; }

    juce::Font make (juce::Typeface::Ptr face, float size, float spacing)
    {
        // If a font could not be read for any reason, fall back to the system font rather than draw nothing.
        juce::FontOptions o = face != nullptr ? juce::FontOptions (face) : juce::FontOptions();
        juce::Font f (o.withPointHeight (size));
        if (spacing > 0.0f)
            f = f.withExtraKerningFactor (spacing / f.getHeight());
        return f;
    }
}

juce::Font WlStyle::font (float size, bool medium, float spacing)
{
    return make (medium ? faces().medium : faces().regular, size, spacing);
}

juce::Font WlStyle::titleFont()
{
    return make (faces().title, titleSize, 8.0f);
}

void say (juce::Graphics& g, const juce::Component& owner, const juce::String& s, float x, float y, juce::Colour c, float size,
          float spacing, juce::Justification just, bool title)
{
    const auto f = title ? titleFont() : font (size, false, spacing);
    textIn (g, s, f, x, y, c, just);
    if (auto* log = TextLog::open())
    {
        const float w = widthOf (s, f);
        const float left = just == juce::Justification::centredLeft ? x : just == juce::Justification::centredRight ? x - w : x - w * 0.5f;
        log->push_back ({ &owner, s, { left, y - size * 0.72f, w, size * 0.92f } });
    }
}

// ------------------------------------------------------------------------------------------------ look

WlLookAndFeel::WlLookAndFeel()
{
    setColour (juce::PopupMenu::backgroundColourId, menu());
    setColour (juce::PopupMenu::textColourId, text());
    setColour (juce::PopupMenu::highlightedBackgroundColourId, lampFill());
    setColour (juce::PopupMenu::highlightedTextColourId, text());
    // The closed menu's own label stays invisible: drawComboBox writes the (shortened) name itself.
    setColour (juce::ComboBox::textColourId, juce::Colours::transparentBlack);
    setColour (juce::ComboBox::backgroundColourId, panel());
    setColour (juce::ComboBox::outlineColourId, gold());
    setColour (juce::ComboBox::arrowColourId, gold());
    setColour (juce::BubbleComponent::backgroundColourId, menu());
    setColour (juce::BubbleComponent::outlineColourId, gold());
    setColour (juce::Label::textColourId, text());
}

juce::String WlLookAndFeel::shownName (const juce::String& s, int boxWidth)
{
    const int i = widthOf (s, comboFont()) <= comboRoom (boxWidth) ? -1 : s.indexOfChar ('(');
    return i > 0 ? s.substring (0, i).trim() : s;
}

void WlLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos, float start, float end,
                                      juce::Slider&)
{
    const auto r = juce::Rectangle<float> ((float) x, (float) y, (float) w, (float) h);
    const float u = juce::jmin (r.getWidth(), r.getHeight()) / 62.0f;     // one panel unit
    const auto c = r.getCentre();
    auto disc = [&] (float radius, juce::Colour fill, juce::Colour line, float lw)
    {
        g.setColour (fill);
        g.fillEllipse (c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f);
        g.setColour (line);
        g.drawEllipse (c.x - radius, c.y - radius, radius * 2.0f, radius * 2.0f, lw);
    };
    disc (22.0f * u, skirt(), skirtLine(), 1.2f * u);
    disc (16.0f * u, cap(), capLine(), 0.8f * u);

    const float a = start + pos * (end - start);
    const float sx = std::sin (a), sy = -std::cos (a);
    juce::Path p;
    p.startNewSubPath (c.x + 5.0f * u * sx, c.y + 5.0f * u * sy);
    p.lineTo (c.x + 15.0f * u * sx, c.y + 15.0f * u * sy);
    g.setColour (pointer());
    g.strokePath (p, juce::PathStrokeType (2.0f * u, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void WlLookAndFeel::drawComboBox (juce::Graphics& g, int w, int h, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) w, (float) h).reduced (0.5f);
    g.setColour (gold());
    g.drawRoundedRectangle (r, r.getHeight() * 0.5f, 0.8f);
    juce::Path chevron;
    const float cx = (float) w - 13.0f, cy = (float) h * 0.5f;
    chevron.startNewSubPath (cx - 4.0f, cy - 2.5f);
    chevron.lineTo (cx, cy + 2.5f);
    chevron.lineTo (cx + 4.0f, cy - 2.5f);
    g.strokePath (chevron, juce::PathStrokeType (0.9f));
    // the chosen name, centred in the room left of the chevron
    say (g, box, shownName (box.getText(), w), (float) (w - 14) * 0.5f, (float) h * 0.5f + 4.0f, text(), 11.0f, 0.6f);
}

void WlLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBorderSize (juce::BorderSize<int> (0));
    label.setBounds (0, 0, box.getWidth() - 14, box.getHeight());
    label.setFont (comboFont());
}

// ------------------------------------------------------------------------------------------------ knob and value

WlKnob::WlKnob (juce::AudioProcessorValueTreeState& state, const char* paramId)
    : juce::Slider (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::NoTextBox)
{
    setRotaryParameters (juce::degreesToRadians (-135.0f), juce::degreesToRadians (135.0f), true);
    setMouseDragSensitivity (180);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, paramId, *this);
    if (auto* p = state.getParameter (paramId))
        setDoubleClickReturnValue (true, p->convertFrom0to1 (p->getDefaultValue()));   // double-click: back to default
}

void WlValue::paint (juce::Graphics& g)
{
    say (g, *this, text, (float) getWidth() * 0.5f, 11.0f, muted(), 11.0f);
}

// ------------------------------------------------------------------------------------------------ lamps

WlLamps::WlLamps (juce::RangedAudioParameter& p, juce::StringArray l, Kind k)
    : param (p), labels (std::move (l)), kind (k),
      attachment (p, [this] (float v) { selected = juce::roundToInt (v); repaint(); }, nullptr)
{
    attachment.sendInitialUpdate();
}

void WlLamps::paint (juce::Graphics& g)
{
    const int n = kind == Kind::List ? labels.size() : 1;
    const float rowH = (float) getHeight() / (float) n;
    for (int i = 0; i < n; ++i)
    {
        const float cy = rowH * ((float) i + 0.5f);
        const bool on = kind == Kind::List ? selected == i : selected == 1;
        drawLamp (g, 9.0f, cy, on, on ? 3.2f : 3.0f);
        say (g, *this, labels[i], 19.0f, cy + 4.0f, on ? text() : muted(), 10.5f, 1.2f, juce::Justification::centredLeft);
    }
}

void WlLamps::mouseDown (const juce::MouseEvent& e)
{
    if (! isEnabled()) return;
    if (kind == Kind::Option) attachment.setValueAsCompleteGesture (selected == 1 ? 0.0f : 1.0f);
    else attachment.setValueAsCompleteGesture ((float) juce::jlimit (0, labels.size() - 1, (int) ((float) e.y / (float) getHeight() * (float) labels.size())));
}

// ------------------------------------------------------------------------------------------------ button

void WlButton::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    if (down)
    {
        g.setColour (lampFill());
        g.fillRoundedRectangle (r, r.getHeight() * 0.5f);
    }
    g.setColour (down ? lamp() : gold());
    g.drawRoundedRectangle (r, r.getHeight() * 0.5f, down ? 1.1f : 0.7f);
    say (g, *this, label, r.getCentreX(), r.getCentreY() + 4.0f, text(), 10.5f, 1.2f);
}

void WlButton::mouseDown (const juce::MouseEvent&)
{
    if (! isEnabled()) return;
    down = true;
    repaint();
    if (onPress) onPress();
}

void WlButton::mouseUp (const juce::MouseEvent&)
{
    if (! down) return;
    down = false;
    repaint();
    if (onRelease) onRelease();
}

// ------------------------------------------------------------------------------------------------ seed

WlSeedBox::WlSeedBox (juce::RangedAudioParameter& p)
    : param (p), attachment (p, [this] (float v) { value = juce::roundToInt (v); repaint(); }, nullptr)
{
    addChildComponent (editor);
    editor.setJustification (juce::Justification::centred);
    editor.setInputRestrictions (4, "0123456789");
    editor.setFont (font (13.0f));
    editor.setColour (juce::TextEditor::backgroundColourId, panel());
    editor.setColour (juce::TextEditor::textColourId, text());
    editor.setColour (juce::TextEditor::outlineColourId, gold());
    editor.setColour (juce::TextEditor::focusedOutlineColourId, lamp());
    editor.onReturnKey = [this] { type (editor.getText()); };
    editor.onFocusLost = [this] { if (editor.isVisible()) type (editor.getText()); };
    editor.onEscapeKey = [this] { editor.setVisible (false); repaint(); };
    attachment.sendInitialUpdate();
}

void WlSeedBox::resized() { editor.setBounds (getLocalBounds()); }

void WlSeedBox::type (const juce::String& s)
{
    editor.setVisible (false);
    if (s.getIntValue() > 0) attachment.setValueAsCompleteGesture ((float) juce::jlimit (1, 9999, s.getIntValue()));
    repaint();
}

void WlSeedBox::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (gold());
    g.drawRoundedRectangle (r, 5.0f, 0.8f);
    if (! editor.isVisible())
        say (g, *this, juce::String (value), r.getCentreX(), r.getCentreY() + 5.0f, text(), 13.0f, 1.0f);
}

void WlSeedBox::mouseDown (const juce::MouseEvent&) { dragStart = value; dragging = false; }

void WlSeedBox::mouseDrag (const juce::MouseEvent& e)
{
    const int steps = -e.getDistanceFromDragStartY() / 2;
    if (! dragging && steps == 0) return;
    if (! dragging) { dragging = true; attachment.beginGesture(); }
    attachment.setValueAsPartOfGesture ((float) juce::jlimit (1, 9999, dragStart + steps));
}

void WlSeedBox::mouseUp (const juce::MouseEvent&)
{
    if (dragging) attachment.endGesture();
    dragging = false;
}

void WlSeedBox::mouseDoubleClick (const juce::MouseEvent&)
{
    editor.setText (juce::String (value), false);
    editor.setVisible (true);
    editor.grabKeyboardFocus();
    editor.selectAll();
    repaint();
}
