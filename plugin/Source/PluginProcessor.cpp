#include "PluginProcessor.h"
#include "PluginEditor.h"

void WanderlineDisplay::write (const wl::Status& s)
{
    seq.fetch_add (1, std::memory_order_acq_rel);
    running = s.running ? 1 : 0; pitch = s.pitch; sounding = s.sounding ? 1 : 0;
    size = s.phrase.size; index = s.phraseIndex; reused = s.reused ? 1 : 0;
    held = s.held ? 1 : 0; back = s.back; pickedKey = s.pickedKey;
    for (int i = 0; i < wl::kMaxPhrase; ++i) ticks[i] = i < s.phrase.size ? s.phrase.note[i].ticks : 0;
    seq.fetch_add (1, std::memory_order_acq_rel);
}

bool WanderlineDisplay::read (Snapshot& s) const
{
    const uint32_t a = seq.load (std::memory_order_acquire);
    if (a & 1u) return false;
    s.running = running.load(); s.pitch = pitch.load(); s.sounding = sounding.load();
    s.size = size.load(); s.index = index.load(); s.reused = reused.load();
    s.held = held.load(); s.back = back.load(); s.pickedKey = pickedKey.load();
    for (int i = 0; i < wl::kMaxPhrase; ++i) s.ticks[i] = ticks[i].load();
    return seq.load (std::memory_order_acquire) == a;
}

bool WanderlineDisplay::Snapshot::operator== (const Snapshot& o) const
{
    return running == o.running && pitch == o.pitch && sounding == o.sounding && size == o.size && index == o.index
           && reused == o.reused && held == o.held && back == o.back && pickedKey == o.pickedKey && std::equal (std::begin (ticks), std::end (ticks), std::begin (o.ticks));
}

WanderlineAudioProcessor::WanderlineAudioProcessor()
    : AudioProcessor (BusesProperties()),   // a MIDI effect: no audio buses
      apvts (*this, nullptr, "Wanderline", WlParams::createLayout()),
      reader (apvts)
{
    newSeed();                              // each new copy of the plugin gets its own melody; a saved project brings its Seed back
    apvts.addParameterListener (WlParams::reseed, this);
    apvts.addParameterListener (WlParams::root, this);
    out.ensureSize (8192);
    startTimerHz (30);
}

WanderlineAudioProcessor::~WanderlineAudioProcessor()
{
    stopTimer();
    apvts.removeParameterListener (WlParams::reseed, this);
    apvts.removeParameterListener (WlParams::root, this);
}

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

// Sets Root: the engine already plays in the new key; here the Root control is moved to match, so that the panel, Logic
// and the saved project show it.
void WanderlineAudioProcessor::followPlayedRoot()
{
    const int r = rootAsked.exchange (-1);
    if (r < 0) return;
    if (auto* p = apvts.getParameter (WlParams::root))
        if (juce::roundToInt (p->convertFrom0to1 (p->getValue())) != r)
        {
            following = juce::Thread::getCurrentThreadId();
            p->beginChangeGesture();
            p->setValueNotifyingHost (p->convertTo0to1 ((float) r));
            p->endChangeGesture();
            following = nullptr;
        }
}

// Reseed Walk acts each time it switches on (a click on the panel, Logic's controls or automation).
// Root moved by anyone but followPlayedRoot: the control decides the key again.
void WanderlineAudioProcessor::parameterChanged (const juce::String& id, float value)
{
    if (id == WlParams::root)
    {
        if (following.load() != juce::Thread::getCurrentThreadId())
        {
            rootAsked = -1;
            rootTouched = true;
        }
        return;
    }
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
    constexpr int kMaxCommands = 1024;
    struct Kept { juce::uint8 data[3]; };           // a player's note message, to be passed on in its place

    struct BufferSink final : wl::Sink
    {
        juce::MidiBuffer& buffer;
        const Kept* kept;
        BufferSink (juce::MidiBuffer& b, const Kept* k) : buffer (b), kept (k) {}
        void note (int offset, double, bool on, int pitch, int velocity) override
        {   // the script's notes go out on channel 1
            buffer.addEvent (on ? juce::MidiMessage::noteOn (1, pitch, (juce::uint8) velocity)
                                : juce::MidiMessage::noteOff (1, pitch), offset);
        }
        void through (int offset, int ref) override
        {
            if (ref >= 0 && ref < kMaxCommands) buffer.addEvent (kept[ref].data, 3, offset);
        }
    };
}

// The whole MIDI path. What a key played in does is the Notes In control:
//   Reseeds Walk      -> reseeds the walk (as in the script); the key and its release are not passed on
//   Sets Root         -> its note name becomes the Root; not passed on
//   Passes Through    -> passed on, in its place among the melody's notes; the pitch is the player's while held
//   Key Picks Melody  -> starts the melody that belongs to this key and the Seed; not passed on
// A release is treated as its press was, even if the control has moved since.
//   All Notes Off / All Sound Off -> every note the plugin sent is switched off; the message passes on
//   Everything else (controllers, pitch bend, pressure, program changes, ...) passes on unchanged, in order
//   Bypassed          -> every note the plugin sent is switched off; everything passes through
void WanderlineAudioProcessor::process (juce::MidiBuffer& midi, int numSamples, bool bypassed)
{
    out.clear();
    const int last = juce::jmax (0, numSamples - 1);
    Kept kept[kMaxCommands];
    BufferSink sink (out, kept);
    const wl::Block block = transport (numSamples);

    {
        const juce::SpinLock::ScopedTryLockType lock (heldLock);
        if (lock.isLocked() && heldLoaded)
        {
            engine.restoreHeld (heldPhrase, heldBack);
            heldLoaded = false;
        }
    }
    if (rootTouched.exchange (false)) engine.releasePlayedRoot();
    const wl::Params params = reader.read();     // after the above: a project being loaded has set its controls first

    wl::Command commands[kMaxCommands];
    int count = 0;
    auto add = [&] (wl::Command::Type t, int at, int value = 0, int channel = 0, int ref = -1)
    {
        if (count < kMaxCommands) commands[count++] = { t, at, value, channel, ref };
    };
    // Keys that restart or re-root: of several at exactly the same instant, the lowest counts.
    auto addKey = [&] (wl::Command::Type t, int at, int key)
    {
        if (count > 0 && commands[count - 1].type == t && commands[count - 1].offset == at)
            commands[count - 1].value = juce::jmin (commands[count - 1].value, key);
        else
            add (t, at, key);
    };
    for (int i = juce::jmin (16, pendingReseeds.exchange (0)); i > 0; --i) add (wl::Command::Type::Reseed, 0);

    if (bypassed) engine.bypass (block, sink);       // first: nothing of the melody's may follow a key pressed in this block

    for (const auto meta : midi)
    {
        const auto m = meta.getMessage();
        const int at = juce::jlimit (0, last, meta.samplePosition);
        if (m.isNoteOnOrOff())
        {
            const int ch = m.getChannel() - 1, key = m.getNoteNumber();
            const bool down = m.isNoteOn();           // velocity 1..127 (JUCE counts velocity 0 as a note-off)
            // a message to be passed on by the engine, in its place; if there is no room for it, it passes here
            auto give = [&] (wl::Command::Type t)
            {
                if (count < kMaxCommands)
                {
                    std::memcpy (kept[count].data, m.getRawData(), 3);
                    add (t, at, key, ch, count);
                }
                else
                {
                    out.addEvent (m, at);
                    engine.trackKey (ch, key, down);
                }
            };
            if (bypassed)
            {
                swallowed[ch][key] = false;
                passed[ch][key] = down;
                engine.trackKey (ch, key, down);
                out.addEvent (m, at);
            }
            else if (down && params.notesIn == wl::kPassesThrough)
            {
                swallowed[ch][key] = false;
                passed[ch][key] = true;
                give (wl::Command::Type::KeyDown);
            }
            else if (down)
            {
                swallowed[ch][key] = true;
                if (params.notesIn == wl::kSetsRoot)        addKey (wl::Command::Type::Root, at, key);
                else if (params.notesIn == wl::kKeyPicks)   addKey (wl::Command::Type::PickKey, at, key);
                else                                        add (wl::Command::Type::Reseed, at);
            }
            else if (passed[ch][key])
            {
                passed[ch][key] = swallowed[ch][key] = false;
                give (wl::Command::Type::KeyUp);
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

    if (! bypassed) engine.process (params, block, commands, count, sink);

    const int asked = engine.takeRootRequest();
    if (asked >= 0) rootAsked = asked;
    {
        const juce::SpinLock::ScopedTryLockType lock (heldLock);
        if (lock.isLocked() && ! heldLoaded)
            if (! engine.heldPhrase (heldPhrase, heldBack)) { heldPhrase.size = 0; heldBack = 0; }
    }

    midi.swapWith (out);
    display.write (engine.status());
}

int WanderlineAudioProcessor::getZoom() const
{
    return juce::jlimit (0, kZoomCount - 1, (int) apvts.state.getProperty ("zoom", 1));
}
void WanderlineAudioProcessor::setZoom (int i) { apvts.state.setProperty ("zoom", juce::jlimit (0, kZoomCount - 1, i), nullptr); }

namespace
{
    juce::String writePhrase (const wl::Phrase& p, int back)
    {
        juce::StringArray notes;
        for (int i = 0; i < p.size; ++i) notes.add (juce::String (p.note[i].degree) + ":" + juce::String (p.note[i].ticks));
        return juce::String (back) + ";" + notes.joinIntoString (",");
    }
    void readPhrase (const juce::String& s, wl::Phrase& p, int& back)
    {
        p.size = 0;
        back = juce::jlimit (0, wl::kMaxMemory, s.upToFirstOccurrenceOf (";", false, false).getIntValue());
        for (const auto& n : juce::StringArray::fromTokens (s.fromFirstOccurrenceOf (";", false, false), ",", ""))
            if (n.containsChar (':') && p.size < wl::kMaxPhrase)
                p.note[p.size++] = { juce::jlimit (0, 35, n.upToFirstOccurrenceOf (":", false, false).getIntValue()),
                                     juce::jlimit (1, 4, n.fromFirstOccurrenceOf (":", false, false).getIntValue()) };
    }
}

void WanderlineAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    if (auto xml = state.createXml())
    {
        xml->setAttribute ("pluginVersion", JucePlugin_VersionString);
        wl::Phrase held;
        int back = 0;
        {
            const juce::SpinLock::ScopedLockType lock (heldLock);
            held = heldPhrase;
            back = heldBack;
        }
        if (held.size > 0 && apvts.getRawParameterValue (WlParams::hold)->load() > 0.5f)
            xml->setAttribute ("heldPhrase", writePhrase (held, back));
        copyXmlToBinary (*xml, destData);
    }
}

void WanderlineAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
        {
            loading = true;                // opening a project never presses a button
            wl::Phrase held;
            int back = 0;
            readPhrase (xml->getStringAttribute ("heldPhrase"), held, back);
            xml->removeAttribute ("heldPhrase");
            apvts.replaceState (juce::ValueTree::fromXml (*xml));
            if (auto* p = apvts.getParameter (WlParams::reseed)) p->setValueNotifyingHost (0.0f);
            reseedDown = false;
            pendingReseeds = 0;
            rootAsked = -1;
            rootTouched = true;
            {
                const juce::SpinLock::ScopedLockType lock (heldLock);
                heldPhrase = held;
                heldBack = back;
                heldLoaded = true;
            }
            loading = false;
        }
}

juce::AudioProcessorEditor* WanderlineAudioProcessor::createEditor() { return new WanderlineAudioProcessorEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new WanderlineAudioProcessor(); }
