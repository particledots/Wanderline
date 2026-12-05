#include "PluginProcessor.h"
#include "PluginEditor.h"

void WanderlineDisplay::write (const wl::Status& s)
{
    seq.fetch_add (1, std::memory_order_acq_rel);
    running = s.running ? 1 : 0; pitch = s.pitch; sounding = s.sounding ? 1 : 0;
    size = s.phrase.size; index = s.phraseIndex; reused = s.reused ? 1 : 0;
    for (int i = 0; i < wl::kMaxPhrase; ++i) ticks[i] = i < s.phrase.size ? s.phrase.note[i].ticks : 0;
    seq.fetch_add (1, std::memory_order_acq_rel);
}

bool WanderlineDisplay::read (Snapshot& s) const
{
    const uint32_t a = seq.load (std::memory_order_acquire);
    if (a & 1u) return false;
    s.running = running.load(); s.pitch = pitch.load(); s.sounding = sounding.load();
    s.size = size.load(); s.index = index.load(); s.reused = reused.load();
    for (int i = 0; i < wl::kMaxPhrase; ++i) s.ticks[i] = ticks[i].load();
    return seq.load (std::memory_order_acquire) == a;
}

bool WanderlineDisplay::Snapshot::operator== (const Snapshot& o) const
{
    return running == o.running && pitch == o.pitch && sounding == o.sounding && size == o.size && index == o.index
           && reused == o.reused && std::equal (std::begin (ticks), std::end (ticks), std::begin (o.ticks));
}

WanderlineAudioProcessor::WanderlineAudioProcessor()
    : AudioProcessor (BusesProperties()),   // a MIDI effect: no audio buses
      apvts (*this, nullptr, "Wanderline", WlParams::createLayout()),
      reader (apvts)
{
    newSeed();                              // each new copy of the plugin gets its own melody; a saved project brings its Seed back
    apvts.addParameterListener (WlParams::reseed, this);
    out.ensureSize (8192);
}

WanderlineAudioProcessor::~WanderlineAudioProcessor() { apvts.removeParameterListener (WlParams::reseed, this); }

void WanderlineAudioProcessor::newSeed()
{
    if (auto* p = apvts.getParameter (WlParams::seed))
    {
        const int now = juce::roundToInt (p->convertFrom0to1 (p->getValue()));
        int next = now;
        while (next == now) next = 1 + juce::Random::getSystemRandom().nextInt (WlParams::kMaxSeed);
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 ((float) next));
        p->endChangeGesture();
    }
}

// Reseed Walk acts each time it switches on (a click on the panel, Logic's controls or automation).
void WanderlineAudioProcessor::parameterChanged (const juce::String&, float value)
{
    const bool down = value > 0.5f;
    if (down && ! reseedDown.exchange (down) && ! loading) ++pendingReseeds;
    reseedDown = down;
}

bool WanderlineAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    return layouts.getMainOutputChannelSet().isDisabled() && layouts.getMainInputChannelSet().isDisabled();
}

// Logic may call these when it stops, resets or rebuilds the plugin. A MIDI effect cannot send MIDI from here, so
// the next block starts by switching off every note the plugin has sent.
void WanderlineAudioProcessor::prepareToPlay (double, int) { engine.reset(); out.ensureSize (8192); }
void WanderlineAudioProcessor::releaseResources()          { engine.reset(); }
void WanderlineAudioProcessor::reset()                     { engine.reset(); }

void WanderlineAudioProcessor::processBlock (juce::AudioBuffer<float>& b, juce::MidiBuffer& m)          { process (m, b.getNumSamples(), false); }
void WanderlineAudioProcessor::processBlock (juce::AudioBuffer<double>& b, juce::MidiBuffer& m)         { process (m, b.getNumSamples(), false); }
void WanderlineAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& b, juce::MidiBuffer& m)  { process (m, b.getNumSamples(), true); }
void WanderlineAudioProcessor::processBlockBypassed (juce::AudioBuffer<double>& b, juce::MidiBuffer& m) { process (m, b.getNumSamples(), true); }

wl::Block WanderlineAudioProcessor::transport (int numSamples)
{
    wl::Block b;
    b.numSamples = numSamples;
    b.sampleRate = getSampleRate() > 0.0 ? getSampleRate() : 44100.0;
    if (auto* head = getPlayHead())
        if (auto pos = head->getPosition())
        {
            b.playing = pos->getIsPlaying();
            if (auto bpm = pos->getBpm()) b.bpm = *bpm;
            if (auto ppq = pos->getPpqPosition()) { b.ppq = *ppq; b.havePosition = true; }
            if (auto loop = pos->getLoopPoints())
            {
                b.looping = pos->getIsLooping();
                b.loopStart = loop->ppqStart;
                b.loopEnd = loop->ppqEnd;
            }
        }
    return b;
}

namespace
{
    struct BufferSink final : wl::Sink
    {
        juce::MidiBuffer& buffer;
        explicit BufferSink (juce::MidiBuffer& b) : buffer (b) {}
        void note (int offset, double, bool on, int pitch, int velocity) override
        {   // the script's notes go out on channel 1
            buffer.addEvent (on ? juce::MidiMessage::noteOn (1, pitch, (juce::uint8) velocity)
                                : juce::MidiMessage::noteOff (1, pitch), offset);
        }
    };
}

// The whole MIDI path.
//   A note played in   -> reseeds the walk (as in the script); the note and its release are not passed on
//   All Notes Off / All Sound Off -> every note the plugin sent is switched off; the message passes on
//   Everything else (controllers, pitch bend, pressure, program changes, ...) passes on unchanged, in order
//   Bypassed           -> every note the plugin sent is switched off; everything passes through
void WanderlineAudioProcessor::process (juce::MidiBuffer& midi, int numSamples, bool bypassed)
{
    out.clear();
    const int last = juce::jmax (0, numSamples - 1);
    BufferSink sink (out);
    const wl::Block block = transport (numSamples);

    static constexpr int kMaxCommands = 256;
    wl::Command commands[kMaxCommands];
    int count = 0;
    auto add = [&] (wl::Command::Type t, int at) { if (count < kMaxCommands) commands[count++] = { t, at }; };
    for (int i = juce::jmin (16, pendingReseeds.exchange (0)); i > 0; --i) add (wl::Command::Type::Reseed, 0);

    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        const int at = juce::jlimit (0, last, meta.samplePosition);
        if (m.isNoteOnOrOff())
        {
            const int ch = m.getChannel() - 1, key = m.getNoteNumber();
            if (bypassed)
            {
                swallowed[ch][key] = false;
                out.addEvent (m, at);
            }
            else if (m.isNoteOn())             // velocity 1..127 (JUCE counts velocity 0 as a note-off)
            {
                swallowed[ch][key] = true;
                add (wl::Command::Type::Reseed, at);
            }
            else if (swallowed[ch][key])
                swallowed[ch][key] = false;
            else
                out.addEvent (m, at);          // a release we never kept the press of: harmless to pass on
        }
        else
        {
            if (! bypassed && (m.isAllNotesOff() || m.isAllSoundOff())) add (wl::Command::Type::AllOff, at);
            out.addEvent (m, at);
        }
    }

    if (bypassed) engine.bypass (block, sink);
    else          engine.process (reader.read(), block, commands, count, sink);

    midi.swapWith (out);
    display.write (engine.status());
}

int WanderlineAudioProcessor::getZoom() const
{
    return juce::jlimit (0, kZoomCount - 1, (int) apvts.state.getProperty ("zoom", 1));
}
void WanderlineAudioProcessor::setZoom (int i) { apvts.state.setProperty ("zoom", juce::jlimit (0, kZoomCount - 1, i), nullptr); }

void WanderlineAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    if (auto xml = state.createXml())
    {
        xml->setAttribute ("pluginVersion", JucePlugin_VersionString);
        copyXmlToBinary (*xml, destData);
    }
}

void WanderlineAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            loading = true;                // opening a project never presses a button
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            if (auto* p = apvts.getParameter (WlParams::reseed)) p->setValueNotifyingHost (0.0f);
            reseedDown = false;
            pendingReseeds = 0;
            loading = false;
        }
}

juce::AudioProcessorEditor* WanderlineAudioProcessor::createEditor() { return new WanderlineAudioProcessorEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new WanderlineAudioProcessor(); }
