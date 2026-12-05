// WanderlineCheck: runs the plugin layer without a host. The build workflow runs it on every push and fails if any
// check fails.
//
//   1. The control list is exactly what each shipped version had (ids, order, ranges, defaults, menu lists):
//      golden files layout-<version>.txt.
//   2. Projects saved by each shipped version (golden saved states, every control away from its default) load unchanged,
//      and their melody is the same one the engine gives for those values.
//   3. It is a MIDI effect: no audio buses, MIDI in and out, no latency, no tail.
//   4. The MIDI path: notes played in reseed and are kept, everything else passes on unchanged and in order; the plugin
//      sends exactly what the engine sends, at several sample rates and block sizes.
//   5. Seed and On Play: a saved project brings its melody back; a new copy picks its own Seed; Reseed Walk acts once
//      per press.
//   6. Automation of every control, transport stop, jumps, cycle, reset, All Notes Off and bypass: no stray or stuck note.
//   7. Stuck-note fuzz through the real plugin.
//   8. The extras of 0.2.0 through the plugin: Notes In (the Root control follows a key; keys that pass through are never
//      cut off), Hold saved with the project, and at the defaults the plugin still sends what the frozen 0.1.0 engine does.
//   9. The panel: title inside its ornaments at five zoom sizes (also in the drawn pixels); every text fits and none
//      touches another; no controls overlap; the stored artwork is used; the live update is much cheaper than drawing the
//      whole panel. --snapshot <folder> writes pictures of it.

#include "PluginEditor.h"
#include "PluginProcessor.h"
#include "wl010/Engine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <vector>

static int checks = 0, failures = 0;

#define CHECK(cond, ...)                                                   \
    do {                                                                   \
        ++checks;                                                          \
        if (! (cond)) {                                                    \
            if (++failures <= 40) {                                        \
                std::printf ("FAIL line %d: %s   ", __LINE__, #cond);      \
                std::printf (__VA_ARGS__);                                 \
                std::printf ("\n"); }                                      \
        }                                                                  \
    } while (0)

static std::vector<juce::RangedAudioParameter*> allParams (WanderlineAudioProcessor& proc)
{
    std::vector<juce::RangedAudioParameter*> v;
    for (auto* base : proc.getParameters())
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*> (base)) v.push_back (p);
    return v;
}
static int steps (juce::RangedAudioParameter* p)
{
    const auto& r = p->getNormalisableRange();
    return juce::roundToInt ((r.end - r.start) / juce::jmax (1.0f, r.interval)) + 1;
}
static void setIndex (juce::RangedAudioParameter* p, int i) { p->setValueNotifyingHost (p->convertTo0to1 (p->getNormalisableRange().start + (float) i)); }
static int getIndex (juce::RangedAudioParameter* p) { return juce::roundToInt (p->convertFrom0to1 (p->getValue()) - p->getNormalisableRange().start); }
static juce::RangedAudioParameter* get (WanderlineAudioProcessor& p, const char* id) { return p.getValueTreeState().getParameter (id); }
static void set (WanderlineAudioProcessor& p, const char* id, int value)
{
    auto* prm = get (p, id);
    prm->setValueNotifyingHost (prm->convertTo0to1 ((float) value));
}

struct FakeHead final : juce::AudioPlayHead
{
    bool playing = false, looping = false;
    double ppq = 0.0, bpm = 120.0, loopStart = 0.0, loopEnd = 4.0;
    juce::Optional<PositionInfo> getPosition() const override
    {
        PositionInfo i;
        i.setIsPlaying (playing);
        i.setPpqPosition (ppq);
        i.setBpm (bpm);
        i.setIsLooping (looping);
        i.setLoopPoints (LoopPoints { loopStart, loopEnd });
        return i;
    }
};

struct Out { long long at; int pos; juce::MidiMessage m; };

// A plugin in a pretend host, with the book kept on every note it sends.
struct Rig
{
    WanderlineAudioProcessor proc;
    FakeHead head;
    double sr;
    long long clock = 0;
    int on[128] {};
    int problems = 0;
    std::vector<Out> notes;
    explicit Rig (double rate = 48000.0) : sr (rate)
    {
        proc.setPlayHead (&head);
        proc.setRateAndBufferSizeDetails (sr, 512);
        proc.prepareToPlay (sr, 512);
        // A new copy of the plugin picks a random Seed; the checks must be the same on every run, so each rig starts on one.
        auto* s = proc.getValueTreeState().getParameter (WlParams::seed);
        s->setValueNotifyingHost (s->convertTo0to1 (4271.0f));
    }
    std::vector<Out> run (int n, juce::MidiBuffer midi = {}, bool bypassed = false, bool book = true)
    {
        juce::AudioBuffer<float> audio (0, n);
        if (bypassed) proc.processBlockBypassed (audio, midi);
        else          proc.processBlock (audio, midi);
        std::vector<Out> v;
        for (const auto meta : midi)
        {
            const auto m = meta.getMessage();
            v.push_back ({ clock + meta.samplePosition, meta.samplePosition, m });
            if (meta.samplePosition < 0 || meta.samplePosition > juce::jmax (0, n - 1)) ++problems;
            if (book && m.isNoteOnOrOff())
            {
                const int k = m.getNoteNumber();
                if (m.isNoteOn()) { if (on[k] || m.getChannel() != 1) ++problems; on[k] = 1; }
                else              { if (! on[k]) ++problems; on[k] = 0; }
                notes.push_back (v.back());
            }
        }
        clock += n;
        if (head.playing) head.ppq += n * head.bpm / 60.0 / sr;
        return v;
    }
    void playTo (double ppq, int n = 512) { head.playing = true; while (head.ppq < ppq - 1e-9) run (n); }
    void stop() { head.playing = false; run (256); run (256); }
    int sounding() const { int c = 0; for (int v : on) c += v; return c; }
};

static std::vector<int> melody (const std::vector<Out>& v, size_t from = 0)
{
    std::vector<int> r;
    for (size_t i = from; i < v.size(); ++i)
        if (v[i].m.isNoteOn()) { r.push_back (v[i].m.getNoteNumber()); r.push_back (v[i].m.getVelocity()); }
    return r;
}

// ------------------------------------------------------------------------------------------------ 1 and 2: controls, projects

static juce::StringArray dumpLayout (WanderlineAudioProcessor& proc)
{
    juce::StringArray lines;
    int i = 0;
    for (auto* p : allParams (proc))
    {
        const auto& r = p->getNormalisableRange();
        juce::String line;
        line << i++ << " " << p->paramID << " v" << p->getVersionHint() << " | " << p->getName (100)
             << " | range " << juce::String (r.start, 4) << ".." << juce::String (r.end, 4) << " step " << juce::String (r.interval, 4)
             << " | default " << juce::String (p->convertFrom0to1 (p->getDefaultValue()), 4);
        if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (p)) line << " | choices " << c->choices.joinIntoString (";");
        if (dynamic_cast<juce::AudioParameterBool*> (p) != nullptr) line << " | switch";
        lines.add (line);
    }
    return lines;
}

static const char* const kVersions[] = { "0.1.0", "0.2.0" };      // every version that shipped a golden list and state

static int goldenIndex (juce::RangedAudioParameter* p, int i)
{
    if (p->paramID == WlParams::reseed) return 0;         // a button: never saved as pressed
    const int n = steps (p), def = juce::roundToInt (p->convertFrom0to1 (p->getDefaultValue()) - p->getNormalisableRange().start);
    int v = (i * 7 + 3) % n;
    if (v == def) v = (v + 1) % n;
    return v;
}

static void writeGoldenFiles (const juce::File& dir)
{   // writes the golden files of THIS version only, and never overwrites a version that already shipped
    Rig rig;
    auto& proc = rig.proc;
    const juce::String version (JucePlugin_VersionString);
    const auto layout = dir.getChildFile ("layout-" + version + ".txt"), state = dir.getChildFile ("state-" + version + ".xml");
    if (layout.existsAsFile() || state.existsAsFile()) { std::printf ("golden files for %s already exist: not touched\n", version.toRawUTF8()); return; }
    layout.replaceWithText (dumpLayout (proc).joinIntoString ("\n") + "\n");
    auto params = allParams (proc);
    for (int i = 0; i < (int) params.size(); ++i) setIndex (params[(size_t) i], goldenIndex (params[(size_t) i], i));
    proc.setZoom (3);
    rig.playTo (16.0);                      // Hold is on in these values: the project saves a held phrase too
    rig.stop();
    juce::MemoryBlock mb;
    proc.getStateInformation (mb);
    state.replaceWithText (juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize())->toString());
    std::printf ("wrote %s and %s\n", layout.getFullPathName().toRawUTF8(), state.getFullPathName().toRawUTF8());
}

static juce::String savedAttribute (WanderlineAudioProcessor& p, const char* name)
{
    juce::MemoryBlock mb;
    p.getStateInformation (mb);
    return juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize())->getStringAttribute (name);
}

static void testControlsAndProjects (const juce::File& dir)
{
    for (const char* version : kVersions)
    {
        WanderlineAudioProcessor fresh;
        const auto now = dumpLayout (fresh);
        juce::StringArray old;
        old.addLines (dir.getChildFile (juce::String ("layout-") + version + ".txt").loadFileAsString());
        old.removeEmptyStrings();
        CHECK (old.size() == WlParams::kNumControls, "reference list %s has %d controls", version, old.size());
        CHECK (now.size() == WlParams::kNumControls, "%d controls", now.size());
        int same = 0;
        for (int i = 0; i < old.size() && i < now.size(); ++i)
        {
            if (old[i] == now[i]) ++same;
            else std::printf ("control %d differs from %s:\n   shipped: %s\n   now:     %s\n", i, version, old[i].toRawUTF8(), now[i].toRawUTF8());
        }
        CHECK (same == old.size(), "%d of %d controls identical to %s", same, old.size(), version);
        std::printf ("control list: %d controls, %d identical to %s\n", now.size(), same, version);

        const auto xml = juce::parseXML (dir.getChildFile (juce::String ("state-") + version + ".xml"));
        CHECK (xml != nullptr && xml->getStringAttribute ("pluginVersion") == version, "golden project of %s readable", version);
        if (xml == nullptr) continue;
        juce::MemoryBlock mb;
        juce::AudioProcessor::copyXmlToBinary (*xml, mb);
        Rig rig;
        rig.proc.setStateInformation (mb.getData(), (int) mb.getSize());
        auto params = allParams (rig.proc);
        int restored = 0;
        for (int i = 0; i < (int) params.size(); ++i) restored += getIndex (params[(size_t) i]) == goldenIndex (params[(size_t) i], i) ? 1 : 0;
        CHECK (restored == (int) params.size(), "%d of %d controls restored from the %s project", restored, (int) params.size(), version);
        CHECK (rig.proc.getZoom() == 3, "window size restored");
        const auto held = xml->getStringAttribute ("heldPhrase");
        CHECK (held.isNotEmpty() == (juce::String (version) != "0.1.0"), "%s: held phrase in the golden project", version);
        CHECK (savedAttribute (rig.proc, "heldPhrase") == held, "%s: kept when saved again at once", version);
        rig.playTo (64.0);
        CHECK (melody (rig.notes).size() > 20, "the %s project plays", version);
        if (held.isNotEmpty()) CHECK (savedAttribute (rig.proc, "heldPhrase") == held, "%s: the held phrase is the one playing", version);
        rig.stop();
        CHECK (rig.sounding() == 0 && rig.problems == 0, "and stops cleanly (%d)", rig.problems);
        std::printf ("project saved by %s: %d of %d controls restored\n", version, restored, (int) params.size());
    }
}

// ------------------------------------------------------------------------------------------------ 3 and 4: flags, MIDI

struct EngineLog final : wl::Sink
{
    long long clock = 0;
    std::vector<std::array<long long, 3>> v;
    void note (int offset, double, bool on, int pitch, int velocity) override { v.push_back ({ clock + offset, on ? velocity : 0, pitch }); }
};

static void testMidi()
{
    {
        WanderlineAudioProcessor proc;
        CHECK (proc.isMidiEffect() && proc.acceptsMidi() && proc.producesMidi(), "MIDI effect, MIDI in and out");
        CHECK (proc.getBusCount (true) == 0 && proc.getBusCount (false) == 0, "no audio buses");
        CHECK (proc.getLatencySamples() == 0 && proc.getTailLengthSeconds() <= 0.0, "no latency, no tail");
        CHECK (proc.getName() == "Wanderline", "name");
    }
    // The plugin sends exactly what the engine sends: same samples, same notes
    std::mt19937 g (5);
    long long compared = 0;
    for (const double sr : { 44100.0, 48000.0, 96000.0 })
        for (int run = 0; run < 20; ++run)
        {
            Rig rig (sr);
            wl::Engine engine;
            EngineLog log;
            rig.head.playing = true;
            rig.head.bpm = 60 + (int) (g() % 150);
            set (rig.proc, WlParams::seed, 1 + (int) (g() % 9999));
            set (rig.proc, WlParams::rate, (int) (g() % 6));
            set (rig.proc, WlParams::scale, (int) (g() % 28));
            WlParams::Reader reader (rig.proc.getValueTreeState());
            static constexpr int sizes[6] = { 1, 16, 64, 512, 1024, 4096 };
            const int fixed = run < 6 ? sizes[run] : 0;
            wl010::Engine old;
            struct OldLog final : wl010::Sink
            {
                long long clock = 0;
                std::vector<std::array<long long, 3>> v;
                void note (int offset, double, bool on, int pitch, int velocity) override { v.push_back ({ clock + offset, on ? velocity : 0, pitch }); }
            } oldLog;
            for (int i = 0; i < 900; ++i)
            {
                const int n = fixed > 0 ? fixed : 1 + (int) (g() % 2048);
                wl::Block b;
                b.playing = b.havePosition = true; b.ppq = rig.head.ppq; b.bpm = rig.head.bpm; b.sampleRate = sr; b.numSamples = n;
                log.clock = rig.clock;
                engine.process (reader.read(), b, nullptr, 0, log);
                const auto now = reader.read();
                wl010::Params q;
                q.rate = now.rate; q.scale = now.scale; q.seed = now.seed;
                wl010::Block c;
                c.playing = c.havePosition = true; c.ppq = b.ppq; c.bpm = b.bpm; c.sampleRate = sr; c.numSamples = n;
                oldLog.clock = rig.clock;
                old.process (q, c, nullptr, 0, oldLog);
                rig.run (n);
            }
            CHECK (oldLog.v == log.v, "at the defaults the same as 0.1.0 (%d events, then %d)", (int) log.v.size(), (int) oldLog.v.size());
            CHECK (log.v.size() == rig.notes.size(), "plugin %d events, engine %d", (int) rig.notes.size(), (int) log.v.size());
            for (size_t i = 0; i < std::min (log.v.size(), rig.notes.size()); ++i)
            {
                const auto& o = rig.notes[i];
                CHECK (o.at == log.v[i][0] && o.m.getNoteNumber() == log.v[i][2] && (o.m.isNoteOn() ? o.m.getVelocity() : 0) == log.v[i][1], "event %d differs", (int) i);
                ++compared;
            }
        }
    std::printf ("plugin = engine: %lld notes on and off at the same samples\n", compared);
    CHECK (compared > 5000, "enough compared");

    // Other MIDI passes through unchanged and in order; notes played in are kept and reseed
    Rig a, b;
    set (a.proc, WlParams::seed, 42); set (b.proc, WlParams::seed, 42);
    a.playTo (4.0); b.playTo (4.0);
    juce::MidiBuffer in;
    in.addEvent (juce::MidiMessage::controllerEvent (3, 1, 64), 10);
    in.addEvent (juce::MidiMessage::pitchWheel (3, 9000), 20);
    in.addEvent (juce::MidiMessage::channelPressureChange (3, 50), 30);
    in.addEvent (juce::MidiMessage::programChange (3, 7), 40);
    in.addEvent (juce::MidiMessage::aftertouchChange (3, 60, 9), 50);
    in.addEvent (juce::MidiMessage::controllerEvent (3, 64, 127), 60);
    auto out = a.run (512, in, false, false);
    int passed = 0, last = -1;
    for (auto& o : out) if (! o.m.isNoteOnOrOff()) { ++passed; CHECK (o.pos > last && o.pos == 10 * passed && o.m.getChannel() == 3, "order and position"); last = o.pos; }
    CHECK (passed == 6, "6 other messages passed on (%d)", passed);
    Rig c, d;
    set (c.proc, WlParams::seed, 42); set (d.proc, WlParams::seed, 42);
    c.playTo (4.0); d.playTo (4.0);
    juce::MidiBuffer note, release;
    note.addEvent (juce::MidiMessage::noteOn (5, 23, (juce::uint8) 100), 0);
    release.addEvent (juce::MidiMessage::noteOff (5, 23), 0);
    auto on = c.run (512, note);
    for (auto& o : on) CHECK (! (o.m.isNoteOnOrOff() && o.m.getChannel() == 5), "the note played in is not passed on");
    d.run (512);
    c.playTo (6.0); d.playTo (6.0);
    for (auto& o : c.run (512, release)) CHECK (! (o.m.isNoteOnOrOff() && o.m.getChannel() == 5), "nor its release");
    d.run (512);
    c.playTo (40.0); d.playTo (40.0);
    CHECK (melody (c.notes) != melody (d.notes), "a note played in reseeds the walk");
    CHECK (c.problems == 0, "reseeding: %d problems", c.problems);
    juce::MidiBuffer stray;
    stray.addEvent (juce::MidiMessage::noteOff (7, 40), 3);
    int through = 0;
    for (auto& o : d.run (64, stray, false, false)) through += o.m.isNoteOff() && o.m.getChannel() == 7 ? 1 : 0;
    CHECK (through == 1, "a release whose press the plugin never saw passes on");
}

// ------------------------------------------------------------------------------------------------ 5: Seed, On Play, Reseed

static std::vector<int> fromTop (Rig& r, double to = 32.0)
{
    const size_t first = r.notes.size();
    r.head.ppq = 0.0;
    r.playTo (to);
    auto m = melody (r.notes, first);
    r.stop();
    return m;
}

static void testSeed()
{
    Rig a;
    set (a.proc, WlParams::seed, 4271);
    const auto tune = fromTop (a);
    CHECK (tune.size() > 60, "plays on defaults");
    CHECK (fromTop (a) == tune, "From Seed: the same tune on the next Play");
    juce::MemoryBlock saved;
    a.proc.getStateInformation (saved);
    Rig b;
    b.proc.setStateInformation (saved.getData(), (int) saved.getSize());
    CHECK (getIndex (get (b.proc, WlParams::seed)) == 4270, "Seed saved with the project");
    CHECK (fromTop (b) == tune, "a reopened project plays the same tune");
    set (a.proc, WlParams::onPlay, 1);
    CHECK (fromTop (a) != tune, "Carry On moves on");

    int distinct = 0, previous = -1;
    for (int i = 0; i < 12; ++i) { WanderlineAudioProcessor p; const int s = getIndex (get (p, WlParams::seed)); distinct += s != previous ? 1 : 0; previous = s; }
    CHECK (distinct >= 8, "new copies pick their own Seed (%d changes in 12)", distinct);
    const int before = getIndex (get (a.proc, WlParams::seed));
    a.proc.newSeed();
    CHECK (getIndex (get (a.proc, WlParams::seed)) != before, "NEW picks another Seed");

    // Reseed Walk: once per switch-on, never from loading a project
    auto reseeded = [&] (std::function<void (Rig&)> what)
    {
        Rig r, plain;
        set (r.proc, WlParams::seed, 7); set (plain.proc, WlParams::seed, 7);
        r.playTo (4.0); plain.playTo (4.0);
        what (r);
        r.playTo (24.0); plain.playTo (24.0);
        return melody (r.notes);
    };
    const auto none = reseeded ([] (Rig&) {});
    const auto once = reseeded ([] (Rig& r) { set (r.proc, WlParams::reseed, 1); r.run (512); set (r.proc, WlParams::reseed, 0); });
    const auto held = reseeded ([] (Rig& r) { set (r.proc, WlParams::reseed, 1); r.run (512); r.run (512); set (r.proc, WlParams::reseed, 1); });
    const auto quick = reseeded ([] (Rig& r) { set (r.proc, WlParams::reseed, 1); set (r.proc, WlParams::reseed, 0); r.run (512); });
    CHECK (once != none, "Reseed Walk acts");
    CHECK (quick != none, "also a press shorter than a block");
    CHECK (held.size() > 10 && held != none, "held down it acts");
    const auto loaded = reseeded ([] (Rig& r) {
        juce::MemoryBlock mb; r.proc.getStateInformation (mb);
        auto xml = juce::AudioProcessor::getXmlFromBinary (mb.getData(), (int) mb.getSize());
        for (auto* e : xml->getChildIterator()) if (e->getStringAttribute ("id") == WlParams::reseed) e->setAttribute ("value", 1.0);
        juce::MemoryBlock changed; juce::AudioProcessor::copyXmlToBinary (*xml, changed);
        r.proc.setStateInformation (changed.getData(), (int) changed.getSize()); });
    CHECK (loaded == none, "opening a project saved with the button down does not press it");
}

// ------------------------------------------------------------------------------------------------ 6 and 7: nothing stuck

static void testStops()
{
    auto sustained = [] (Rig& r) { set (r.proc, WlParams::gate, 100); set (r.proc, WlParams::phraseRest, 0); r.playTo (3.1, 128);
                                 while (r.sounding() == 0 && r.head.ppq < 8.0) r.run (128);      // not in a rest
                                 CHECK (r.sounding() > 0, "a note is sounding"); };
    { Rig r; sustained (r); r.stop(); CHECK (r.sounding() == 0 && r.problems == 0, "stop"); }
    { Rig r; sustained (r); r.proc.reset(); r.head.playing = false; r.run (64); CHECK (r.sounding() == 0, "reset"); }
    { Rig r; sustained (r); r.proc.releaseResources(); r.proc.prepareToPlay (48000.0, 512); r.head.playing = false; r.run (64); CHECK (r.sounding() == 0, "released and prepared again"); }
    { Rig r; sustained (r); juce::MidiBuffer m; m.addEvent (juce::MidiMessage::allNotesOff (1), 0); r.head.playing = false; r.run (64, m); CHECK (r.sounding() == 0, "All Notes Off"); }
    { Rig r; sustained (r); r.run (128, {}, true); CHECK (r.sounding() == 0, "bypass"); r.playTo (8.0); r.stop(); CHECK (r.sounding() == 0 && r.problems == 0, "and back"); }
    { Rig r; sustained (r); r.head.ppq = 40.0; r.playTo (41.0, 128); r.stop(); CHECK (r.sounding() == 0 && r.problems == 0, "jump"); }
    { Rig r; r.head.looping = true; set (r.proc, WlParams::gate, 100); r.head.playing = true;
      for (int i = 0; i < 3000; ++i) { r.run (480); if (r.head.ppq >= r.head.loopEnd - 1e-9) r.head.ppq = r.head.loopStart; }
      r.stop(); CHECK (r.sounding() == 0 && r.problems == 0 && r.notes.size() > 100, "cycle"); }
    { Rig r; r.head.playing = false; for (int i = 0; i < 200; ++i) r.run (512); CHECK (r.notes.empty(), "silent while stopped"); }
}

static void testAutomation()
{
    Rig r;
    auto params = allParams (r.proc);
    for (auto* p : params) for (int i = 0; i < juce::jmin (steps (p), 200); ++i) { setIndex (p, i); r.run (64); }
    CHECK (r.notes.empty(), "stopped: moving every control sends no notes (%d)", (int) r.notes.size());
    for (auto* p : params) p->setValueNotifyingHost (p->getDefaultValue());
    r.head.playing = true;
    for (int pass = 0; pass < 2; ++pass)
        for (auto* p : params)
        {
            for (int i = 0; i < steps (p); i += juce::jmax (1, steps (p) / 150)) { setIndex (p, i); r.run (pass == 0 ? 512 : 4096); }
            p->setValueNotifyingHost (p->getDefaultValue());
        }
    r.stop();
    CHECK (r.sounding() == 0 && r.problems == 0, "playing: automating every control leaves nothing stuck (%d sounding, %d problems)", r.sounding(), r.problems);
    CHECK (r.notes.size() > 500, "and it played (%d)", (int) r.notes.size());
}

static void fuzz (bool withBypass, unsigned seed)
{
    std::mt19937 g (seed);
    auto roll = [&] (int n) { return (int) (g() % (unsigned) n); };
    Rig r;
    auto params = allParams (r.proc);
    long long blocks = 0;
    for (int i = 0; i < 40000; ++i, ++blocks)
    {
        if (roll (8) == 0) { auto* p = params[(size_t) roll ((int) params.size())]; setIndex (p, roll (steps (p))); }
        if (roll (40) == 0) r.head.playing = ! r.head.playing;
        if (roll (60) == 0) r.head.ppq = roll (200) * 0.25 + (roll (2) ? 0.0 : roll (1000) / 1000.0);
        if (roll (100) == 0) { r.head.looping = ! r.head.looping; r.head.loopStart = roll (8); r.head.loopEnd = r.head.loopStart + 1 + roll (8); }
        if (roll (90) == 0) r.proc.reset();
        const int n = roll (30) == 0 ? roll (2) : 2 + roll (2048);
        juce::MidiBuffer in;
        if (roll (25) == 0)
        {
            const int at = roll (juce::jmax (1, n));
            switch (roll (4))
            {
                case 0: in.addEvent (juce::MidiMessage::noteOn (1 + roll (16), roll (128), (juce::uint8) (1 + roll (127))), at); break;
                case 1: in.addEvent (juce::MidiMessage::noteOff (1 + roll (16), roll (128)), at); break;
                case 2: in.addEvent (juce::MidiMessage::allNotesOff (1), at); break;
                default: in.addEvent (juce::MidiMessage::controllerEvent (1, 1, roll (128)), at); break;
            }
        }
        const bool bypassed = withBypass && roll (30) == 0;
        // notes played in and passed through (bypass, unknown releases) are not the plugin's: keep them off the book
        std::vector<Out> out = r.run (n, in, bypassed, false);
        for (auto& o : out)
        {
            if (! o.m.isNoteOnOrOff()) continue;
            bool passed = false;
            for (const auto meta : in) passed = passed || (meta.samplePosition == o.pos && meta.getMessage().getDescription() == o.m.getDescription());
            if (passed) continue;
            const int k = o.m.getNoteNumber();
            if (o.m.isNoteOn()) { if (r.on[k]) ++r.problems; r.on[k] = 1; }
            else                { if (! r.on[k]) ++r.problems; r.on[k] = 0; }
        }
        int expected = r.proc.soundingCount();
        CHECK (r.sounding() == expected, "block %d: %d sounding, the plugin thinks %d", i, r.sounding(), expected);
        if (r.head.looping && r.head.ppq >= r.head.loopEnd && r.head.ppq < r.head.loopEnd + 1.0) r.head.ppq = r.head.loopStart;
    }
    r.stop();
    CHECK (r.sounding() == 0 && r.problems == 0, "fuzz: %d sounding, %d problems", r.sounding(), r.problems);
    std::printf ("stuck-note fuzz through the plugin%s: %lld blocks, nothing left sounding\n", withBypass ? " with bypass" : "", blocks);
}

// ------------------------------------------------------------------------------------------------ 8: the extras

static juce::MidiBuffer key (bool down, int note, int channel = 1, int at = 0, int velocity = 7)
{
    juce::MidiBuffer m;
    m.addEvent (down ? juce::MidiMessage::noteOn (channel, note, (juce::uint8) velocity) : juce::MidiMessage::noteOff (channel, note, (juce::uint8) 5), at);
    return m;
}
static bool inMajor (int pitch, int root) { const int d = (pitch - root + 120) % 12; return d == 0 || d == 2 || d == 4 || d == 5 || d == 7 || d == 9 || d == 11; }

static void testNotesIn()
{
    {   // Sets Root
        Rig r;
        set (r.proc, WlParams::notesIn, 1);
        r.playTo (4.0, 480);
        auto both = key (true, 66, 1, 0);
        both.addEvent (juce::MidiMessage::noteOn (1, 62, (juce::uint8) 7), 0);      // two at the same instant: the lowest, D
        const size_t first = r.notes.size();
        for (auto& o : r.run (480, both, false, true)) CHECK (! (o.m.isNoteOn() && o.m.getVelocity() == 7), "the key is not heard");
        r.playTo (8.0, 480);
        CHECK (getIndex (get (r.proc, WlParams::root)) == 0, "the control waits for the message thread");
        r.proc.followPlayedRoot();
        CHECK (getIndex (get (r.proc, WlParams::root)) == 2, "Root follows the key (%d)", getIndex (get (r.proc, WlParams::root)));
        r.run (480, key (false, 62)); r.run (480, key (false, 66));
        r.playTo (20.0, 480);
        int notes = 0;
        for (size_t i = first + 1; i < r.notes.size(); ++i) if (r.notes[i].m.isNoteOn()) { CHECK (inMajor (r.notes[i].m.getNoteNumber(), 2), "%d in D major", r.notes[i].m.getNoteNumber()); ++notes; }
        CHECK (notes > 20, "played in D (%d)", notes);
        // before the control has followed, the next key already counts; a turn of the control wins
        r.run (480, key (true, 64)); r.playTo (24.0, 480);
        set (r.proc, WlParams::root, 5);
        r.run (480); r.proc.followPlayedRoot();
        CHECK (getIndex (get (r.proc, WlParams::root)) == 5, "the control moved by hand stays");
        const size_t second = r.notes.size();
        r.playTo (40.0, 480);
        for (size_t i = second; i < r.notes.size(); ++i) if (r.notes[i].m.isNoteOn()) CHECK (inMajor (r.notes[i].m.getNoteNumber(), 5), "%d in F major", r.notes[i].m.getNoteNumber());
        r.stop();
        CHECK (r.sounding() == 0 && r.problems == 0, "Sets Root: %d problems", r.problems);
    }
    {   // Passes Through, and a release treated as its press was
        auto count = [] (const std::vector<Out>& v, bool down) { int n = 0; for (auto& o : v) if (o.m.getChannel() == 9) n += (down ? o.m.isNoteOn() : o.m.isNoteOff()) ? 1 : 0; return n; };
        Rig r;
        set (r.proc, WlParams::notesIn, 2);
        auto v = r.run (256, key (true, 100, 9, 3), false, false);
        CHECK (count (v, true) == 1 && v.size() == 1 && v[0].pos == 3 && v[0].m.getVelocity() == 7, "passes while stopped");
        set (r.proc, WlParams::notesIn, 0);
        CHECK (count (r.run (256, key (false, 100, 9), false, false), false) == 1, "its release passes after the control moved");
        CHECK (count (r.run (256, key (true, 101, 9), false, false), true) == 0, "kept");
        set (r.proc, WlParams::notesIn, 2);
        CHECK (count (r.run (256, key (false, 101, 9), false, false), false) == 0, "and its release kept");
    }
    {   // Key Picks Melody
        auto after = [] (int note, double at)
        {
            Rig r;
            set (r.proc, WlParams::notesIn, 3);
            r.playTo (at, 480);
            const size_t first = r.notes.size();
            r.run (480, key (true, note)); r.playTo (at + 20.0, 480);
            CHECK (r.proc.getDisplay().pickedKey.load() == note, "shown");
            auto m = melody (r.notes, first); m.resize (60);
            return m;
        };
        CHECK (after (60, 4.0) == after (60, 9.0), "the same key, the same melody");
        CHECK (after (60, 4.0) != after (61, 4.0), "another key, another melody");
    }
    // Passes Through, as the instrument hears it: a key held down is never cut off, nor doubled, by the melody
    std::mt19937 g (31);
    auto roll = [&] (int n) { return (int) (g() % (unsigned) n); };
    long long keys = 0;
    for (int run = 0; run < 60; ++run)
    {
        Rig r;
        set (r.proc, WlParams::notesIn, 2); set (r.proc, WlParams::octaveRange, 1); set (r.proc, WlParams::gate, 100);
        bool mine[128] {}, theirs[128] {};
        int clashes = 0;
        for (int i = 0; i < 500; ++i)
        {
            if (roll (40) == 0) r.head.playing = ! r.head.playing;
            if (roll (60) == 0) r.head.ppq = roll (100) * 0.25;
            const int n = 2 + roll (1500);
            juce::MidiBuffer in;
            bool down[128];
            std::copy (std::begin (mine), std::end (mine), down);
            if (roll (6) == 0)
                for (int j = 1 + roll (3), at = 0; j > 0; --j)
                {
                    at = roll (3) == 0 ? at : at + roll (juce::jmax (1, n - at));
                    const int note = 36 + roll (14);
                    down[note] = ! down[note];
                    in.addEvent (down[note] ? juce::MidiMessage::noteOn (1, note, (juce::uint8) 7) : juce::MidiMessage::noteOff (1, note, (juce::uint8) 5), juce::jmin (at, n - 1));
                }
            const bool bypassed = roll (25) == 0;
            for (auto& o : r.run (n, in, bypassed, false))
            {
                const int k = o.m.getNoteNumber(), vel = o.m.getVelocity();
                if (o.m.isNoteOn() && vel == 7)       { clashes += theirs[k] ? 1 : 0; mine[k] = true; ++keys; }
                else if (o.m.isNoteOff() && vel == 5) { mine[k] = false; }
                else if (o.m.isNoteOn())              { clashes += mine[k] || theirs[k] ? 1 : 0; theirs[k] = true; }
                else if (o.m.isNoteOff())             { clashes += mine[k] || ! theirs[k] ? 1 : 0; theirs[k] = false; }
            }
            int sounding = 0;
            for (bool b : theirs) sounding += b ? 1 : 0;
            CHECK (sounding == r.proc.soundingCount(), "run %d: the book agrees", run);
        }
        r.head.playing = false;
        juce::MidiBuffer up;
        for (int k = 0; k < 128; ++k) if (mine[k]) up.addEvent (juce::MidiMessage::noteOff (1, k, (juce::uint8) 5), 0);
        int released = 0;
        for (auto& o : r.run (64, up, false, false)) if (o.m.isNoteOff() && o.m.getVelocity() == 5) { mine[o.m.getNoteNumber()] = false; ++released; }
        CHECK (released == up.getNumEvents() && r.proc.soundingCount() == 0, "run %d: all released", run);
        CHECK (clashes == 0, "run %d: %d times the melody and a held key got in each other's way", run, clashes);
    }
    CHECK (keys > 5000, "enough keys (%lld)", keys);
    std::printf ("passes through: %lld keys, none cut off or doubled by the melody\n", keys);
}

static void testHeldProject()
{
    Rig a;
    a.playTo (11.3);
    set (a.proc, WlParams::hold, 1);
    a.playTo (30.0);
    a.stop();
    const auto held = savedAttribute (a.proc, "heldPhrase");
    CHECK (held.isNotEmpty(), "a held phrase is saved");
    juce::MemoryBlock mb;
    a.proc.getStateInformation (mb);
    Rig b;
    b.proc.setStateInformation (mb.getData(), (int) mb.getSize());
    CHECK (savedAttribute (b.proc, "heldPhrase") == held, "saved again before it has run");
    const auto tune = fromTop (a);
    CHECK (tune.size() > 40 && fromTop (a) == tune, "held: the same on every Play");
    CHECK (fromTop (b) == tune, "a reopened project plays the held phrase");
    b.proc.setStateInformation (mb.getData(), (int) mb.getSize());
    CHECK (fromTop (b) == tune, "and again after loading into a running copy");
    set (b.proc, WlParams::hold, 0); b.run (64);
    CHECK (savedAttribute (b.proc, "heldPhrase").isEmpty(), "Hold off: nothing kept");
    Rig plain;
    set (b.proc, WlParams::hold, 1); b.proc.setStateInformation (mb.getData(), (int) mb.getSize());
    juce::MemoryBlock none;
    set (plain.proc, WlParams::hold, 1);
    plain.proc.getStateInformation (none);
    b.proc.setStateInformation (none.getData(), (int) none.getSize());
    CHECK (fromTop (b) == fromTop (plain), "a project without one holds the Seed's first phrase");
    CHECK (a.problems + b.problems == 0, "hold: note problems");
    std::printf ("held phrase: saved with the project and brought back\n");
}

// ------------------------------------------------------------------------------------------------ 9: the panel

static std::vector<TextLog::Entry> textsOf (WanderlineAudioProcessorEditor& ed)
{
    auto& panel = ed.getPanel();
    std::vector<TextLog::Entry> log;
    panel.refresh();
    panel.setStored (false);
    TextLog::open() = &log;
    ed.createComponentSnapshot (ed.getLocalBounds(), true, 1.0f);
    TextLog::open() = nullptr;
    panel.setStored (true);
    for (auto& e : log)    // into panel coordinates
        if (e.owner != &panel) e.box = e.box + panel.getLocalPoint (e.owner, juce::Point<float>());
    return log;
}

static void checkTexts (WanderlineAudioProcessorEditor& ed, const char* what, int& seen)
{
    const auto log = textsOf (ed);
    auto& panel = ed.getPanel();
    seen += (int) log.size();
    CHECK (log.size() > 70, "%s: %d texts drawn", what, (int) log.size());
    const juce::Rectangle<float> whole (0, 0, WanderlinePanel::W, WanderlinePanel::H);
    for (size_t i = 0; i < log.size(); ++i)
    {
        const auto& a = log[i];
        CHECK (whole.reduced (4.0f).contains (a.box), "%s: '%s' inside the panel", what, a.text.toRawUTF8());
        if (a.owner != &panel.getBackdrop())    // a text inside a control or view fits inside it
        {
            const auto room = panel.getLocalArea (a.owner, a.owner->getLocalBounds()).toFloat();
            CHECK (a.box.getX() >= room.getX() - 0.5f && a.box.getRight() <= room.getRight() + 0.5f, "%s: '%s' (%.0f wide) fits its %.0f", what, a.text.toRawUTF8(), a.box.getWidth(), room.getWidth());
            if (auto* box = dynamic_cast<const juce::ComboBox*> (a.owner))
                CHECK (a.box.getWidth() <= WlLookAndFeel::comboRoom (box->getWidth()), "%s: menu text '%s' %.0f clear of the arrow", what, a.text.toRawUTF8(), a.box.getWidth());
        }
        for (size_t j = i + 1; j < log.size(); ++j)
            CHECK (! a.box.reduced (0.3f).intersects (log[j].box.reduced (0.3f)), "%s: '%s' touches '%s'", what, a.text.toRawUTF8(), log[j].text.toRawUTF8());
    }
}

static void testPanel()
{
    using namespace WlStyle;
    const float tw = titleWidth();
    CHECK (tw > 150.0f && tw <= titleRight - titleLeft, "title width %.1f fits %.0f", tw, titleRight - titleLeft);
    std::printf ("title \"WANDERLINE\": %.1f of %.0f panel units\n", tw, titleRight - titleLeft);

    for (int z : { 0, 1, 2, 3, 5 })
    {
        Rig r;
        r.proc.setZoom (z);
        std::unique_ptr<juce::AudioProcessorEditor> e (r.proc.createEditorAndMakeActive());
        const float s = (float) WanderlineAudioProcessor::kZoomPercent[z] / 100.0f;
        CHECK (e->getWidth() == juce::roundToInt (840 * s) && e->getHeight() == juce::roundToInt (668 * s), "zoom %d: %dx%d", z, e->getWidth(), e->getHeight());
        const auto img = e->createComponentSnapshot (e->getLocalBounds(), true, 1.0f);
        int inside = 0, spill = 0;
        for (int y = (int) (8 * s); y < (int) (44 * s); ++y)
        {
            for (int x = (int) std::ceil (titleLeft * s); x < (int) (titleRight * s); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++inside;
            for (int x = (int) std::ceil ((ornamentLeftEnd + 1.0f) * s); x < (int) ((titleLeft - 0.5f) * s); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++spill;
            for (int x = (int) std::ceil ((titleRight + 0.5f) * s); x < (int) ((ornamentRightStart - 1.0f) * s); ++x)
                if (img.getPixelAt (x, y).getBrightness() > 0.6f) ++spill;
        }
        CHECK (inside > 100 && spill == 0, "zoom %.0f%%: title drawn between its ornaments (%d lit pixels inside, %d outside)", s * 100, inside, spill);
        r.proc.editorBeingDeleted (e.get());
    }

    Rig r;
    std::unique_ptr<juce::AudioProcessorEditor> e (r.proc.createEditorAndMakeActive());
    auto* ed = dynamic_cast<WanderlineAudioProcessorEditor*> (e.get());
    auto& panel = ed->getPanel();
    CHECK (panel.getBackdrop().getCachedComponentImage() != nullptr, "the fixed artwork is a stored picture");
    CHECK (panel.getStrip().getCachedComponentImage() != nullptr, "the scale strip is a stored picture");
    r.head.playing = true; r.run (64); panel.refresh();
    CHECK (panel.getStrip().litCell() >= 0 && panel.getStrip().getLight().isVisible(), "the sounding note is lit on the strip");
    r.stop(); panel.refresh();
    CHECK (panel.getStrip().litCell() < 0, "and dark after stop");

    // controls: inside the panel, none on top of another
    const auto controls = panel.controls();
    for (size_t i = 0; i < controls.size(); ++i)
    {
        CHECK (panel.getLocalBounds().contains (controls[i]->getBounds()), "%s inside the panel", controls[i]->getComponentID().toRawUTF8());
        for (size_t j = i + 1; j < controls.size(); ++j)
            CHECK (! controls[i]->getBounds().intersects (controls[j]->getBounds()), "%s overlaps %s", controls[i]->getComponentID().toRawUTF8(), controls[j]->getComponentID().toRawUTF8());
    }
    for (const auto& area : panel.liveAreas())
        for (auto* c : controls) CHECK (! area.intersects (c->getBounds()), "live area over %s", c->getComponentID().toRawUTF8());

    // texts: first load, stopped; then every scale, root, range; long values; playing
    int seen = 0;
    r.run (64);
    checkTexts (*ed, "first load", seen);
    for (int sc = 0; sc < 28; ++sc)
        for (int range = 1; range <= 3; ++range)
        {
            set (r.proc, WlParams::scale, sc); set (r.proc, WlParams::octaveRange, range);
            set (r.proc, WlParams::root, (sc + range) % 12 == 0 ? 1 : (sc * 5 + range) % 12);
            set (r.proc, WlParams::baseOctave, 1 + (sc + range) % 6);
            r.head.playing = true; r.run (512);
            checkTexts (*ed, wl::kScaleNames[sc], seen);
        }
    for (int top = 0; top < 2; ++top)
    {
        for (auto* p : allParams (r.proc)) setIndex (p, top ? steps (p) - 1 : 0);
        r.head.playing = true; r.run (512);
        checkTexts (*ed, top ? "all controls at maximum" : "all controls at minimum", seen);
    }
    // every menu entry, in its closed menu
    for (auto* m : panel.menus())
        for (int i = 0; i < m->getNumItems(); ++i)
            CHECK (widthOf (WlLookAndFeel::shownName (m->getItemText (i), m->getWidth()), WlLookAndFeel::comboFont()) <= WlLookAndFeel::comboRoom (m->getWidth()), "menu entry '%s' fits", m->getItemText (i).toRawUTF8());
    // the longest phrase
    set (r.proc, WlParams::lengthMin, 12); set (r.proc, WlParams::lengthMax, 16); set (r.proc, WlParams::lengthVariety, 100);
    r.proc.newSeed(); r.playTo (r.head.ppq + 8.0);
    checkTexts (*ed, "long phrases", seen);
    // the information line at its longest, and what is dimmed
    for (auto* p : allParams (r.proc)) p->setValueNotifyingHost (p->getDefaultValue());
    set (r.proc, WlParams::motifProb, 70); set (r.proc, WlParams::motifMemory, 8); set (r.proc, WlParams::lengthMin, 12); set (r.proc, WlParams::lengthMax, 16);
    set (r.proc, WlParams::notesIn, 3); set (r.proc, WlParams::rate, 5);
    r.head.playing = true; r.run (64, key (true, 1));           // C#-2, the longest key name
    for (int i = 0; i < 20000 && r.proc.getDisplay().back.load() < 2; ++i) r.run (512);
    set (r.proc, WlParams::hold, 1); r.playTo (r.head.ppq + 6.0);
    checkTexts (*ed, "held, from further back, picked by a key", seen);
    int lines = 0;
    for (const auto& t : textsOf (*ed))
        if (t.text.startsWith ("NOTE ") && t.text.contains (" OF "))
        {
            ++lines;
            CHECK (t.text.contains ("HELD") && t.text.contains ("PHRASES BACK") && t.text.contains ("KEY C#-2"), "the line says so: %s", t.text.toRawUTF8());
            CHECK (t.box.getRight() < 655.0f, "clear of the lamps: ends at %.0f", t.box.getRight());
        }
    CHECK (lines == 1, "one information line (%d)", lines);
    auto idle = [&] { juce::StringArray a; for (auto* c : panel.controls()) if (c->getAlpha() < 0.9f) a.add (c->getComponentID()); a.sort (false); return a.joinIntoString (" "); };
    CHECK (idle() == "cadencePull lengthVariety motifMemory motifProb motifVariation phraseMax phraseMin stability", "held: dimmed %s", idle().toRawUTF8());
    set (r.proc, WlParams::hold, 0); panel.refresh();
    CHECK (idle().isEmpty(), "nothing dimmed: %s", idle().toRawUTF8());
    set (r.proc, WlParams::motifProb, 0); set (r.proc, WlParams::rate, 2); panel.refresh();
    CHECK (idle() == "motifMemory motifVariation swing", "no reuse, 1/8T: dimmed %s", idle().toRawUTF8());
    for (auto* c : panel.controls()) CHECK (c->isEnabled(), "%s works", c->getComponentID().toRawUTF8());
    std::printf ("panel texts: %d drawn and checked for room and overlap\n", seen);

    // the panel's buttons and Seed box
    panel.getSeedBox().type ("123");
    CHECK (getIndex (get (r.proc, WlParams::seed)) == 122, "typing a Seed");
    r.proc.editorBeingDeleted (e.get());
    e.reset();

    // drawing cost
    for (float s : { 1.0f, 2.0f })
    {
        Rig p;
        p.proc.setZoom (s > 1.5f ? 5 : 1);
        p.playTo (6.0);
        std::unique_ptr<juce::AudioProcessorEditor> w (p.proc.createEditorAndMakeActive());
        auto* editor = dynamic_cast<WanderlineAudioProcessorEditor*> (w.get());
        juce::Image img (juce::Image::ARGB, w->getWidth(), w->getHeight(), true);
        // What is redrawn while the melody plays: the live row and the lit cell of the strip. (The value texts redraw only
        // when a value changes.)
        juce::RectangleList<int> live;
        editor->getPanel().refresh();
        auto areas = editor->getPanel().liveAreas();
        areas.removeRange (WanderlinePanel::kFirstValueArea, areas.size());
        CHECK (areas.size() == 2, "the live row and the lit cell (%d)", areas.size());
        for (const auto& a : areas)
            live.add (a.toFloat().transformedBy (juce::AffineTransform::scale (s)).getSmallestIntegerContainer());
        auto timeIt = [&] (bool liveOnly, int n)
        {
            const auto t0 = std::chrono::steady_clock::now();
            for (int i = 0; i < n; ++i)
            {
                juce::Graphics g (img);
                if (liveOnly) g.reduceClipRegion (live);
                w->paintEntireComponent (g, true);
            }
            return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t0).count() / n;
        };
        editor->getPanel().setStored (false);
        timeIt (false, 3);
        const double whole = timeIt (false, 30);
        editor->getPanel().setStored (true);
        timeIt (true, 3);
        const double tick = timeIt (true, 90);
        std::printf ("drawing at %.0f%%: live update %.2f ms, whole panel %.2f ms\n", s * 100.0f, tick, whole);
        CHECK (tick < 0.6 * whole, "live update much cheaper than the whole panel (%.2f of %.2f ms)", tick, whole);
        CHECK (tick < (s > 1.5f ? 24.0 : 6.0), "live update %.2f ms (30 a second)", tick);
        p.proc.editorBeingDeleted (w.get());
    }
}

static void snapshots (const juce::File& dir)
{
    dir.createDirectory();
    auto shoot = [&] (const char* name, std::function<void (Rig&)> setup, int zoom = 1)
    {
        Rig r;
        r.proc.setZoom (zoom);
        set (r.proc, WlParams::seed, 4271);
        setup (r);
        std::unique_ptr<juce::AudioProcessorEditor> e (r.proc.createEditorAndMakeActive());
        const auto image = e->createComponentSnapshot (e->getLocalBounds(), true, zoom == 1 ? 2.0f : 1.0f);
        juce::PNGImageFormat png;
        juce::FileOutputStream os (dir.getChildFile (name));
        os.setPosition (0); os.truncate();
        png.writeImageToStream (image, os);
        r.proc.editorBeingDeleted (e.get());
        std::printf ("wrote %s\n", dir.getChildFile (name).getFullPathName().toRawUTF8());
    };
    auto playing = [] (Rig& r) { r.playTo (9.55, 128); };
    shoot ("panel-1-first-load.png", [] (Rig& r) { r.run (64); });
    shoot ("panel-2-playing.png", playing);
    shoot ("panel-3-chromatic-3-octaves.png", [&] (Rig& r) { set (r.proc, WlParams::scale, 27); set (r.proc, WlParams::octaveRange, 3); set (r.proc, WlParams::root, 1);
                                                             set (r.proc, WlParams::lengthMin, 12); set (r.proc, WlParams::lengthMax, 16); set (r.proc, WlParams::lengthVariety, 100); playing (r); });
    shoot ("panel-4-reuse-off.png", [&] (Rig& r) { set (r.proc, WlParams::scale, 12); set (r.proc, WlParams::motifProb, 0); playing (r); });
    shoot ("panel-7-extras.png", [&] (Rig& r) { set (r.proc, WlParams::notesIn, 3); set (r.proc, WlParams::motifMemory, 8); set (r.proc, WlParams::motifProb, 80);
                                                 set (r.proc, WlParams::accent, 40); set (r.proc, WlParams::swing, 33); r.head.playing = true; r.run (64, key (true, 60));
                                                 for (int i = 0; i < 4000 && r.proc.getDisplay().back.load() < 3; ++i) r.run (128);
                                                 set (r.proc, WlParams::hold, 1); r.playTo (r.head.ppq + 1.3, 128); });
    shoot ("panel-5-zoom-75.png", playing, 0);
    shoot ("panel-6-zoom-200.png", playing, 5);
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File golden (WANDERLINE_GOLDEN_DIR);
    for (int i = 1; i < argc; ++i)
    {
        if (juce::String (argv[i]) == "--write-golden") { writeGoldenFiles (golden); return 0; }
        if (juce::String (argv[i]) == "--snapshot" && i + 1 < argc) { snapshots (juce::File::getCurrentWorkingDirectory().getChildFile (argv[i + 1])); return 0; }
    }
    testControlsAndProjects (golden);
    testMidi();
    testSeed();
    testStops();
    testNotesIn();
    testHeldProject();
    testAutomation();
    fuzz (false, 777);
    fuzz (true, 4242);
    testPanel();
    std::printf ("plugin checks: %d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
