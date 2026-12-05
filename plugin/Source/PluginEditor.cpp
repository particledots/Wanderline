#include "PluginEditor.h"

using namespace WlStyle;

namespace
{
    struct KnobPlace { const char* id; int x, y; const char* label; };
    const KnobPlace kKnobs[] = {
        { WlParams::stability,        240, 124, "STABILITY" }, { WlParams::lengthVariety,  328, 124, "LENGTHS" },
        { WlParams::lengthMin,        448, 110, "SHORTEST" }, { WlParams::lengthMax,      572, 110, "LONGEST" },
        { WlParams::cadencePull,      448, 204, "CADENCE" }, { WlParams::phraseRest,     572, 204, "REST" },
        { WlParams::motifProb,        692, 110, "REUSE" }, { WlParams::motifVariation, 782, 110, "VARIATION" },
        { WlParams::motifMemory,      692, 204, "MEMORY" },
        { WlParams::baseOctave,       246, 562, "BASE OCT" }, { WlParams::octaveRange,    328, 562, "RANGE" },
        { WlParams::velocityBase,     432, 562, "VELOCITY" }, { WlParams::velocityVariance, 519, 562, "VARIANCE" },
        { WlParams::gate,             607, 562, "GATE" }, { WlParams::accent,         694, 562, "ACCENT" },
        { WlParams::swing,            782, 562, "SWING" } };

    struct Frame { float x, y, w, h; const char* title; };
    const Frame kFrames[] = {
        { 14.0f, 62.0f, 166.0f, 214.0f, "START" },  { 196.0f, 62.0f, 176.0f, 214.0f, "WALK" },
        { 388.0f, 62.0f, 244.0f, 214.0f, "PHRASE" }, { 648.0f, 62.0f, 178.0f, 214.0f, "MOTIF" },
        { 14.0f, 306.0f, 812.0f, 172.0f, "NOW PLAYING" },
        { 14.0f, 508.0f, 358.0f, 146.0f, "KEY" },    { 388.0f, 508.0f, 438.0f, 146.0f, "TOUCH" } };

    juce::RangedAudioParameter& param (juce::AudioProcessorValueTreeState& a, const char* id)
    {
        auto* p = a.getParameter (id);
        jassert (p != nullptr);
        return *p;
    }
    int value (juce::AudioProcessorValueTreeState& a, const char* id) { return juce::roundToInt (a.getRawParameterValue (id)->load()); }
}

// ================================================================================================ now playing

juce::String WlNowPlaying::noteName (int pitch)
{
    return juce::String (wl::kRootNames[pitch % 12]) + juce::String (pitch / 12 - 2);
}

namespace
{
    // Writes in panel coordinates inside a component that sits at (ox, oy), and keeps the check's text boxes local.
    void writeAt (juce::Graphics& g, const juce::Component& owner, int ox, int oy, const juce::String& s, float x, float y,
                  juce::Colour c, float size, float spacing, juce::Justification j = juce::Justification::centredLeft)
    {
        const size_t before = TextLog::open() != nullptr ? TextLog::open()->size() : 0;
        say (g, owner, s, x, y, c, size, spacing, j);
        if (auto* log = TextLog::open()) if (log->size() > before) log->back().box.translate ((float) -ox, (float) -oy);
    }
    constexpr float kLineRoom = 520.0f;                          // left of the two lamps
    const juce::String& dot() { static const juce::String d = juce::String::fromUTF8 ("  \xc2\xb7  "); return d; }
}

bool WlNowPlaying::refresh()
{
    WanderlineDisplay::Snapshot s;
    if (! proc.getDisplay().read (s) || s == snap) return false;
    snap = s;
    return true;
}

void WlNowPlaying::paint (juce::Graphics& g)
{
    g.addTransform (juce::AffineTransform::translation ((float) -X, (float) -Y));    // panel coordinates from here on
    auto write = [&] (const juce::String& s, float x, float y, juce::Colour c, float size, float spacing)
    { writeAt (g, *this, X, Y, s, x, y, c, size, spacing); };
    const bool running = snap.running != 0;

    write ("NOTE", 30.0f, 340.0f, muted(), 10.0f, 1.4f);
    write (snap.pitch >= 0 ? noteName (snap.pitch) : juce::String ("--"), 30.0f, 370.0f, running ? text() : muted(), 26.0f, 0.5f);

    // The phrase: one shape per note, longer shape = longer note. Gold: played. Blue: now. Ring: to come.
    write ("PHRASE", 124.0f, 340.0f, muted(), 10.0f, 1.4f);
    if (snap.size > 0)
    {
        float total = 0.0f;
        for (int i = 0; i < snap.size; ++i) total += 14.0f + (float) (snap.ticks[i] - 1) * 22.0f + 10.0f;
        const float k = juce::jmin (1.0f, 510.0f / total);
        float x = 124.0f;
        const float cy = 360.0f;
        for (int i = 0; i < snap.size; ++i)
        {
            const float w = (14.0f + (float) (snap.ticks[i] - 1) * 22.0f) * k, h = juce::jmin (14.0f, w);
            const juce::Rectangle<float> r (x, cy - h * 0.5f, w, h);
            if (i == snap.index && running)
            {
                g.setColour (lamp().withAlpha (0.22f));
                g.fillRoundedRectangle (r.expanded (3.0f), (h + 6.0f) * 0.5f);
                g.setColour (lamp());
                g.fillRoundedRectangle (r, h * 0.5f);
            }
            else if (i <= snap.index)
            {
                g.setColour (gold());
                g.fillRoundedRectangle (r, h * 0.5f);
            }
            else
            {
                g.setColour (muted());
                g.drawRoundedRectangle (r.reduced (0.4f), h * 0.5f, 0.9f);
            }
            x += w + 10.0f * k;
        }
    }
    juce::String line ("PRESS PLAY IN LOGIC");
    if (running)
    {
        line = "NOTE " + juce::String (juce::jmax (0, snap.index) + 1) + " OF " + juce::String (snap.size);
        if (snap.held != 0) line << dot() << "HELD";
        if (snap.reused != 0 && snap.back > 1) line << dot() << "FROM " << snap.back << " PHRASES BACK";
        if (snap.pickedKey >= 0) line << dot() << "MELODY OF KEY " << noteName (snap.pickedKey);
        const juce::String longer = line + dot() + "LONGER SHAPE = LONGER NOTE";
        if (widthOf (longer, font (9.5f, false, 1.1f)) <= kLineRoom) line = longer;     // where there is room
    }
    write (line, 124.0f, 390.0f, muted(), 9.5f, 1.1f);

    const bool has = snap.size > 0;
    drawLamp (g, 668.0f, 352.0f, has && ! snap.reused, 3.2f);
    write ("NEW PHRASE", 678.0f, 356.0f, has && ! snap.reused ? text() : muted(), 10.5f, 1.2f);
    drawLamp (g, 668.0f, 374.0f, has && snap.reused, 3.2f);
    write ("MOTIF REUSED", 678.0f, 378.0f, has && snap.reused ? text() : muted(), 10.5f, 1.2f);
}

// ------------------------------------------------------------------------------------------------ scale strip

WlStrip::WlStrip (WanderlineAudioProcessor& p) : proc (p)
{
    setInterceptsMouseClicks (false, false);
    setBufferedToImage (true);
    addChildComponent (light);
    light.setInterceptsMouseClicks (false, false);
}

int WlStrip::cells() const { return wl::kScales[scale].size * range; }
juce::Rectangle<float> WlStrip::cell (int i) const
{
    const float cw = 780.0f / (float) cells();
    return { 30.0f - (float) X + (float) i * cw + 1.5f, 410.0f - (float) Y, cw - 3.0f, 34.0f };
}
// Narrow cells (many notes) leave the octave number off, except on the tonics.
juce::String WlStrip::cellName (int i) const
{
    const int pitch = wl::degreeToNote (i, wl::kScales[scale], root, base);
    const bool narrow = 780.0f / (float) cells() < 34.0f, tonic = i % wl::kScales[scale].size == 0;
    return narrow && ! tonic ? juce::String (wl::kRootNames[pitch % 12]) : WlNowPlaying::noteName (pitch);
}
float WlStrip::cellTextSize() const { return 780.0f / (float) cells() < 34.0f ? 9.0f : 11.0f; }

void WlStrip::refresh (const WanderlineDisplay::Snapshot& snap)
{
    auto& a = proc.getValueTreeState();
    const int r = value (a, WlParams::root), s = value (a, WlParams::scale), b = value (a, WlParams::baseOctave), g = value (a, WlParams::octaveRange);
    const bool changed = r != root || s != scale || b != base || g != range;
    if (changed) { root = r; scale = s; base = b; range = g; repaint(); }
    int now = -1;
    if (snap.running != 0 && snap.sounding != 0)
        for (int i = 0; i < cells() && now < 0; ++i)
            if (wl::degreeToNote (i, wl::kScales[scale], root, base) == snap.pitch) now = i;
    if (now == lit && ! changed) return;
    lit = now;
    light.setVisible (lit >= 0);
    if (lit < 0) return;
    light.name = cellName (lit);
    light.textSize = cellTextSize();
    light.setBounds (cell (lit).expanded (2.0f).getSmallestIntegerContainer());
    light.repaint();
}

void WlStrip::Light::paint (juce::Graphics& g)
{
    auto* strip = static_cast<WlStrip*> (getParentComponent());
    const auto r = strip->cell (strip->lit) - getPosition().toFloat();
    g.setColour (panel());
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (lampFill());
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (lamp());
    g.drawRoundedRectangle (r, 5.0f, 1.4f);
    textIn (g, name, font (textSize), r.getCentreX(), r.getY() + 21.0f, text(), juce::Justification::centred);
}

void WlStrip::paint (juce::Graphics& g)
{
    if (scale < 0) return;
    for (int i = 0; i < cells(); ++i)
    {
        const bool tonic = i % wl::kScales[scale].size == 0;
        const auto r = cell (i);
        g.setColour (gold());
        g.drawRoundedRectangle (r, 5.0f, tonic ? 1.3f : 0.6f);
        say (g, *this, cellName (i), r.getCentreX(), r.getY() + 21.0f, tonic ? text() : muted(), cellTextSize());
    }
    g.addTransform (juce::AffineTransform::translation ((float) -X, (float) -Y));
    writeAt (g, *this, X, Y, (juce::String (wl::kRootNames[root]) + " " + wl::kScaleNames[scale]).toUpperCase() + dot()
                                 + juce::String (range) + (range == 1 ? " OCTAVE" : " OCTAVES"), 30.0f, 464.0f, muted(), 9.5f, 1.2f);
    writeAt (g, *this, X, Y, "HEAVIER OUTLINE = TONIC, WHERE PHRASES LAND", 810.0f, 464.0f, muted(), 9.5f, 1.2f, juce::Justification::centredRight);
}

// ================================================================================================ panel

WanderlinePanel::WanderlinePanel (WanderlineAudioProcessor& p)
    : proc (p), apvts (p.getValueTreeState()), now (p), strip (p), seed (param (p.getValueTreeState(), WlParams::seed))
{
    setLookAndFeel (&lnf);

    backdrop.setBounds (0, 0, W, H);
    backdrop.setInterceptsMouseClicks (false, false);
    backdrop.setBufferedToImage (true);
    addAndMakeVisible (backdrop);

    now.setBounds (WlNowPlaying::X, WlNowPlaying::Y, WlNowPlaying::W, WlNowPlaying::H);
    addAndMakeVisible (now);
    strip.setBounds (WlStrip::X, WlStrip::Y, WlStrip::W, WlStrip::H);
    addAndMakeVisible (strip);

    // Header
    for (int i = 0; i < WanderlineAudioProcessor::kZoomCount; ++i)
        zoomMenu.addItem (juce::String (WanderlineAudioProcessor::kZoomPercent[i]) + "%", i + 1);
    zoomMenu.setSelectedId (proc.getZoom() + 1, juce::dontSendNotification);
    zoomMenu.onChange = [this] { if (onZoomChosen) onZoomChosen (zoomMenu.getSelectedId() - 1); };
    zoomMenu.setBounds (742, 14, 80, 24);
    zoomMenu.setComponentID ("zoom");
    addAndMakeVisible (zoomMenu);

    // Start
    seed.setBounds (28, 100, 80, 26);
    seed.setComponentID (WlParams::seed);
    addAndMakeVisible (seed);
    newSeed.setBounds (116, 101, 52, 24);
    newSeed.setComponentID ("newSeed");
    newSeed.onPress = [this] { proc.newSeed(); };
    addAndMakeVisible (newSeed);
    onPlay = std::make_unique<WlLamps> (param (apvts, WlParams::onPlay), juce::StringArray { "FROM SEED", "CARRY ON" }, WlLamps::Kind::List);
    onPlay->setBounds (25, 155, 140, 36);
    onPlay->setComponentID (WlParams::onPlay);
    addAndMakeVisible (*onPlay);
    reseed.setBounds (28, 196, 140, 26);
    reseed.setComponentID (WlParams::reseed);
    reseedAttachment = std::make_unique<juce::ParameterAttachment> (param (apvts, WlParams::reseed), [] (float) {}, nullptr);
    reseed.onPress = [this] { reseedAttachment->beginGesture(); reseedAttachment->setValueAsPartOfGesture (1.0f); };
    reseed.onRelease = [this] { reseedAttachment->setValueAsPartOfGesture (0.0f); reseedAttachment->endGesture(); };
    addAndMakeVisible (reseed);
    menu (notesMenu, WlParams::notesIn, { 28, 244, 140, 24 });

    menu (rateMenu, WlParams::rate, { 224, 230, 120, 24 });
    menu (rootMenu, WlParams::root, { 30, 544, 72, 24 });
    menu (scaleMenu, WlParams::scale, { 30, 606, 168, 24 });

    for (const auto& k : kKnobs)
    {
        knobs.push_back (std::make_unique<WlKnob> (apvts, k.id));
        auto& knob = *knobs.back();
        knob.setBounds (k.x - 31, k.y - 31, 62, 62);
        knob.setComponentID (k.id);
        addAndMakeVisible (knob);
        values.push_back (std::make_unique<WlValue> (param (apvts, k.id)));
        auto& v = *values.back();
        v.setBounds (k.x - 40, k.y + 46, 80, 15);
        addAndMakeVisible (v);
    }

    hold = std::make_unique<WlLamps> (param (apvts, WlParams::hold), juce::StringArray { "HOLD" }, WlLamps::Kind::Option);
    hold->setBounds (741, 195, 72, 18);
    hold->setComponentID (WlParams::hold);
    addAndMakeVisible (*hold);

    setSize (W, H);
    timerCallback();
    startTimerHz (30);
}

WanderlinePanel::~WanderlinePanel() { stopTimer(); setLookAndFeel (nullptr); }

void WanderlinePanel::menu (juce::ComboBox& b, const char* id, juce::Rectangle<int> r)
{
    if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (&param (apvts, id))) b.addItemList (c->choices, 1);
    menuAttachments.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, id, b));
    b.setBounds (r);
    b.setComponentID (id);
    addAndMakeVisible (b);
}

std::vector<juce::Component*> WanderlinePanel::controls()
{
    std::vector<juce::Component*> v { &seed, &newSeed, &reseed, onPlay.get(), hold.get() };
    for (auto* m : menus()) v.push_back (m);
    for (auto& k : knobs) v.push_back (k.get());
    return v;
}

juce::Array<juce::Rectangle<int>> WanderlinePanel::liveAreas() const
{
    juce::Array<juce::Rectangle<int>> a;
    a.add (now.getBounds());
    if (strip.litCell() >= 0) a.add (strip.getLight().getBounds() + strip.getPosition());
    for (const auto& v : values) a.add (v->getBounds());
    return a;
}

void WanderlinePanel::timerCallback()
{
    if (now.refresh()) now.repaint();
    strip.refresh (now.snapshot());
    for (auto& v : values) v->refresh();
    for (size_t i = 0; i < knobs.size(); ++i)
    {
        const float a = isIdle (knobs[i]->getComponentID()) ? dimAlpha : 1.0f;
        if (std::abs (knobs[i]->getAlpha() - a) > 0.01f) { knobs[i]->setAlpha (a); values[i]->setAlpha (a); }
    }
    if (zoomMenu.getSelectedId() != proc.getZoom() + 1)          // a project loaded while the window is open
    {
        zoomMenu.setSelectedId (proc.getZoom() + 1, juce::dontSendNotification);
        if (onZoomChosen) onZoomChosen (proc.getZoom());
    }
}

// A knob that does nothing at the moment is dimmed (it can still be moved).
bool WanderlinePanel::isIdle (const juce::String& id) const
{
    const bool noReuse = value (apvts, WlParams::motifProb) == 0, held = value (apvts, WlParams::hold) != 0;
    if (held && (id == WlParams::stability || id == WlParams::lengthVariety || id == WlParams::lengthMin || id == WlParams::lengthMax
                 || id == WlParams::cadencePull || id == WlParams::motifProb || id == WlParams::motifVariation || id == WlParams::motifMemory))
        return true;
    if (noReuse && (id == WlParams::motifVariation || id == WlParams::motifMemory)) return true;
    return id == WlParams::swing && value (apvts, WlParams::rate) == wl::kTripletEighths;
}

// ------------------------------------------------------------------------------------------------ fixed artwork

void WanderlinePanel::paintBackdrop (juce::Graphics& g, const juce::Component& on)
{
    g.setColour (panel());
    g.fillRoundedRectangle (getLocalBounds().toFloat(), 12.0f);

    // Header
    say (g, on, "WANDERLINE", 420.0f, titleBaseline, goldText(), titleSize, 0.0f, juce::Justification::centred, true);
    g.setColour (gold());
    g.fillRect (196.0f, 24.6f, ornamentLeftEnd - 196.0f, 0.8f);
    g.fillRect (ornamentRightStart, 24.6f, 644.0f - ornamentRightStart, 0.8f);
    g.fillEllipse (194.2f, 23.2f, 3.6f, 3.6f);
    g.fillEllipse (642.2f, 23.2f, 3.6f, 3.6f);
    say (g, on, "PARTICLEDOTS", 22.0f, 30.0f, muted(), 11.0f, 2.5f, juce::Justification::centredLeft);
    say (g, on, "ZOOM", 732.0f, 30.0f, muted(), 10.0f, 1.2f, juce::Justification::centredRight);

    // Section frames, each with its title set into the top line
    for (const auto& f : kFrames)
    {
        g.setColour (gold());
        g.drawRoundedRectangle (f.x, f.y, f.w, f.h, 10.0f, 0.9f);
        const float tw = textWidth (f.title, 11.5f, false, 2.4f);
        g.setColour (panel());
        g.fillRect (f.x + 12.0f, f.y - 5.0f, tw + 12.0f, 10.0f);
        say (g, on, f.title, f.x + 18.0f, f.y + 4.0f, goldText(), 11.5f, 2.4f, juce::Justification::centredLeft);
    }

    // Knob arcs (7:30 round to 4:30) with a dot at each end, and their labels
    for (const auto& k : kKnobs)
    {
        const float x = (float) k.x, y = (float) k.y, r = 29.0f;
        juce::Path arc;
        arc.addCentredArc (x, y, r, r, 0.0f, juce::degreesToRadians (-135.0f), juce::degreesToRadians (135.0f), true);
        g.setColour (gold());
        g.strokePath (arc, juce::PathStrokeType (0.9f));
        const float d = r * 0.70710678f;
        g.fillEllipse (x - d - 1.8f, y + d - 1.8f, 3.6f, 3.6f);
        g.fillEllipse (x + d - 1.8f, y + d - 1.8f, 3.6f, 3.6f);
        say (g, on, k.label, x, y + 42.0f, text(), 10.5f, 1.2f);
    }

    // Labels
    const auto left = juce::Justification::centredLeft;
    say (g, on, "SEED", 28.0f, 92.0f, text(), 10.5f, 1.2f, left);
    say (g, on, "ON PLAY", 28.0f, 148.0f, text(), 10.5f, 1.2f, left);
    say (g, on, "NOTES IN", 28.0f, 237.0f, text(), 10.5f, 1.2f, left);
    say (g, on, "RATE", 284.0f, 222.0f, text(), 10.5f, 1.2f);
    say (g, on, "ROOT", 66.0f, 536.0f, text(), 10.5f, 1.2f);
    say (g, on, "SCALE", 114.0f, 598.0f, text(), 10.5f, 1.2f);

    // Flow lines (only connections that are true; none crosses another)
    auto flow = [&] (juce::Point<float> from, juce::Point<float> to)
    {
        g.setColour (gold());
        g.drawLine ({ from, to }, 0.9f);
        const auto d = (to - from) / from.getDistanceFrom (to);
        const juce::Point<float> side (-d.y, d.x), base = to - d * 6.0f;
        juce::Path head;
        head.addTriangle (to, base + side * 3.5f, base - side * 3.5f);
        g.fillPath (head);
    };
    flow ({ 180.0f, 182.0f }, { 196.0f, 182.0f });      // Start      -> Walk
    flow ({ 372.0f, 167.0f }, { 388.0f, 167.0f });      // Walk       -> Phrase
    flow ({ 632.0f, 142.0f }, { 648.0f, 142.0f });      // a finished phrase is remembered
    flow ({ 648.0f, 192.0f }, { 632.0f, 192.0f });      // and may come back
    flow ({ 510.0f, 276.0f }, { 510.0f, 306.0f });      // Phrase     -> Now Playing
    flow ({ 193.0f, 508.0f }, { 193.0f, 478.0f });      // Key        -> the notes
    flow ({ 607.0f, 508.0f }, { 607.0f, 478.0f });      // Touch      -> the notes
}

// ================================================================================================ editor

WanderlineAudioProcessorEditor::WanderlineAudioProcessorEditor (WanderlineAudioProcessor& p)
    : juce::AudioProcessorEditor (p), proc (p), panel (p)
{
    addAndMakeVisible (panel);
    panel.setBounds (0, 0, WanderlinePanel::W, WanderlinePanel::H);
    panel.onZoomChosen = [this] (int z) { applyZoom (z); };
    setResizable (false, false);
    applyZoom (proc.getZoom());
}

void WanderlineAudioProcessorEditor::applyZoom (int z)
{
    proc.setZoom (z);
    const float s = (float) WanderlineAudioProcessor::kZoomPercent[proc.getZoom()] / 100.0f;
    setSize (juce::roundToInt ((float) WanderlinePanel::W * s), juce::roundToInt ((float) WanderlinePanel::H * s));
}

void WanderlineAudioProcessorEditor::paint (juce::Graphics& g) { g.fillAll (window()); }

void WanderlineAudioProcessorEditor::resized()
{
    panel.setTransform (juce::AffineTransform::scale ((float) getWidth() / (float) WanderlinePanel::W));
}
