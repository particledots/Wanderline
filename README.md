# Wanderline

An AU MIDI effect for Logic Pro (plus a VST3): a self-playing melody that random-walks a scale in phrases, lands on the tonic
at phrase ends and brings back its own motifs. It is Bryn's Logic Scripter script **Markov Melodic Generator v2** made into a
plugin, by particledots.

Status: **finished. Version 0.2.0 (milestone 2 of 2, the five extras) was tested in Logic on 2026-12-05.** Milestone 1 (0.1.0)
was tested the same day on both Macs.

0.2.0 test result (Bryn, Intel Mac with macOS 12.7.8 and Logic 10.7.8; "works as described"): the answer to all seven test
steps: loads and plays with the five extras working; Hold repeats the same phrase through Stop, Play, save and reopen, and
lets go when switched off; Memory 8 brings back older phrases; Accent and Swing are heard and Swing dims at 1/8T; Sets Root
moves the melody and the Root menu; Passes Through sounds the keys with nothing left ringing; Key Picks Melody gives each
key its own melody, from the beginning. CI (run 47580828773): script comparison 237,454 notes, none different (also on Apple
Silicon); defaults against the frozen 0.1.0 engine 105,613 notes on and off, none different; engine tests 1,798,881 checks;
plugin-layer check 422,725 checks; auval succeeded (aumi Wndl Pdot); pluginval level 5 passed (AU and VST3). Not tested in
Logic: 0.2.0 on the Apple Silicon Mac.

0.1.0 test result (Bryn, M4 Mac mini with macOS Tahoe and Logic 11.2.2, and Intel Mac with macOS 12.7.8 and Logic 10.7.8;
"worked the same on both from what i could tell"): all seven test steps worked: loads and the panel looks right; notes start
on Play and Now Playing follows the sound; Seed 123 gives the same melody again from bar 1 and nothing rings after Stop; a
one-bar cycle with Rest 0 showed no issues; no stuck notes or drift while turning controls, changing Scale, Root and Rate,
moving the playhead and bypassing; keys played in make the melody jump without sounding; resizing works well, and Seed 123
and Zoom 125 % survive save and reopen. CI (run 47573230218): script comparison 237,454 notes, none different (also on Apple
Silicon); engine tests 926,534 checks; plugin-layer check 410,914 checks; auval succeeded (aumi Wndl Pdot); pluginval level 5
passed (AU and VST3).

## Using it

Put Wanderline in a **MIDI FX slot** above any software instrument and press Play. Defaults: C Major, from C1 (Logic's names,
C3 = middle C) over two octaves, 1/16 steps.

- **Start.** **Seed** (1 to 9999) is the melody's number; it is saved with the project. Drag it, double-click to type, or press
  **New** for a random one. **On Play: From Seed** (default) starts the Seed's melody every time you press Play; **Carry On**
  lets it wander on from where it stopped. **Reseed Walk** forgets the current phrase and motif and jumps to a new note;
  with Notes In on Reseeds Walk, playing any note into Wanderline does the same.
- **Walk.** **Stability** (higher: smaller steps), **Lengths** (the script's Note Length Variety), **Rate** (1/4 to 1/32).
- **Phrase.** **Shortest** and **Longest** phrase in notes, **Cadence** (pull to the tonic at the end), **Rest** between phrases.
- **Motif.** **Reuse** (how often the last phrase comes back) and **Variation** (how much it changes; dimmed while Reuse is 0), **Memory** (how many
  of the last phrases can come back, 1 to 8), **Hold** (repeats the current phrase).
- **Key.** **Root**, the script's 28 **scales**, **Base Octave**, **Range**.
- **Touch.** **Velocity**, **Variance**, **Gate**, **Accent** (louder phrase starts and landings), **Swing**.
- **Notes In** (under Start) decides what a key played into Wanderline does.
- **Now Playing** shows the note, the phrase as shapes (longer shape = longer note; gold played, blue now), whether the phrase is
  new or a reused motif, and every note of the scale with the sounding one lit. Tonics have a heavier outline.
- **Zoom** (top right, 75 to 200 %) is saved with the project.

Logic's own list of controls (automation) uses the script's names.

## How it behaves

- **Same seed, same melody:** with From Seed, a project plays the same notes on every Play with the same settings and the same
  automation. Starting in the middle of a song starts the Seed's melody there; it is not "scrubbed" forward from bar 1.
- **Cycle:** the melody keeps wandering through repeats; it does not restart at the cycle point.
- **Reseeds you play by hand** are part of the melody only if they are recorded (as MIDI notes or automation). A Reseed while
  stopped has no lasting effect in From Seed mode, because Play starts from the Seed.
- **Changing Seed while playing** starts that Seed's melody at the next step.
- **New copies** of the plugin each pick their own Seed.
- **MIDI:** what notes played in do is set by Notes In (below). Controllers, pitch bend, pressure, program changes pass
  through. Wanderline's notes go out on channel 1.

## The extras of 0.2.0

At their defaults they change nothing. A change never cuts or stretches a note already sounding.

### Notes In

A key acts from the next step. A release is treated as its press was, even if Notes In has been changed since.

| Setting | What a key does |
|---|---|
| **Reseeds Walk** (default) | The melody jumps, as in the script. The key is not heard. |
| **Sets Root** | Its note name becomes the Root (the octave is ignored) and the Root control moves to match. Last key wins; of keys at exactly the same instant, the lowest. Moving the Root control (or automation on it) takes the key back. |
| **Passes Through** | The key is heard; the melody is not changed. The key owns its pitch: a melody note of that pitch ends as you press, and the melody leaves the pitch out while you hold it. Stop does not end keys you hold. |
| **Key Picks Melody** | Starts, from its beginning, the melody that belongs to this key and the Seed. The key is not heard. With From Seed, Play goes back to the Seed's own melody until a key arrives. |

### Hold

- Repeats the phrase now playing (or just finished, during a rest); switched on from the start, the first phrase.
- Notes and lengths repeat with exactly the Rest setting between rounds. Velocity Variance still varies the loudness. Root,
  Scale, Base Octave, Range, Rate, Gate, Accent and Swing still apply.
- The held phrase survives Stop and Play and is saved with the project. Switching Hold off lets it go: the round in progress
  finishes and the walk goes on. Switching Hold on just after Stop also catches the last phrase heard.
- Reseed Walk, a new Seed, or a key in Reseeds Walk or Key Picks Melody replaces it with the next new phrase.

### Motif Memory, Accent, Swing

- **Memory:** a phrase brought back is chosen from the last 1 to 8, with equal chances. Hold's repeats do not fill the memory.
- **Accent:** the first and last note of each phrase get up to 30 velocity steps louder (never above 127).
- **Swing:** every second step, counted from the start of the song, is late by that percentage of a step (33 % is a triplet
  shuffle). Notes are measured between the swung steps, so at Gate 100 % they meet end to end. No swing at 1/8T (the knob is
  dimmed). In odd time signatures some bars start on a delayed step. A delayed step waiting when Swing is turned down plays at once.

### No stuck notes

- A note's release is decided when it starts. Changing any control never cuts or hangs it; the change applies from the next step.
- Stop, a jump of the playhead, the cycle point, Logic resetting the plugin, All Notes Off / All Sound Off and bypass switch off
  every note Wanderline has sent, at once.
- A pitch that is still sounding when the walk plays it again is switched off first.

## The script and the plugin

The plugin's melody is checked against the script itself on every build (below). Differences, all approved before building:

| | In the script | In Wanderline |
|---|---|---|
| Random numbers | Logic's, different every time | Seeded: the same Seed gives the same melody (so it does not repeat tunes your Scripter copy played) |
| Bug 1: the first step | skipped at Play and at each cycle (a 1/16 late, at 1/4 a whole beat) | played |
| Bug 2: changing Rate while playing | the grid stays off the beat | steps stay on the beat |
| Bug 3: a smaller Scale or Range mid-phrase | can leap far above the range | the note is folded back into the range |

Kept as in the script, although they may look odd: Cadence cannot reach a tonic above the top of the range, so phrases that end
high may not resolve; Phrase Rest adds one step about 30 % of the time; Shortest larger than Longest swaps them; Base Octave 3
starts on Logic's C1; a reseed can overlap the note still sounding.

## Controls (fixed from 0.1.0)

Ids, order, ranges and menus never change; anything new is added at the end.

| # | Name in Logic | Panel | Range | Default | Works from |
|---|---|---|---|---|---|
| 1 | Reseed Walk | Reseed Walk | button | off | 0.1.0 |
| 2 | Root | Root | C to B | C | 0.1.0 |
| 3 | Scale | Scale | 28 scales | Major (Ionian) | 0.1.0 |
| 4 | Base Octave | Base Oct | 1 to 6 | 3 | 0.1.0 |
| 5 | Octave Range | Range | 1 to 3 | 2 | 0.1.0 |
| 6 | Rate | Rate | 1/4, 1/8, 1/8T, 1/16, 1/16T, 1/32 | 1/16 | 0.1.0 |
| 7 | Stability | Stability | 0 to 100 | 60 | 0.1.0 |
| 8 | Phrase Length Min | Shortest | 2 to 12 | 4 | 0.1.0 |
| 9 | Phrase Length Max | Longest | 2 to 16 | 8 | 0.1.0 |
| 10 | Cadence Pull | Cadence | 0 to 100 | 70 | 0.1.0 |
| 11 | Phrase Rest (steps) | Rest | 0 to 8 | 2 | 0.1.0 |
| 12 | Motif Probability | Reuse | 0 to 100 % | 50 | 0.1.0 |
| 13 | Motif Variation | Variation | 0 to 100 | 25 | 0.1.0 |
| 14 | Note Length Variety | Lengths | 0 to 100 | 40 | 0.1.0 |
| 15 | Velocity Base | Velocity | 1 to 127 | 90 | 0.1.0 |
| 16 | Velocity Variance | Variance | 0 to 60 | 20 | 0.1.0 |
| 17 | Gate % | Gate | 10 to 100 % | 80 | 0.1.0 |
| 18 | Seed | Seed | 1 to 9999 | random for each new copy | 0.1.0 |
| 19 | On Play | On Play | From Seed, Carry On | From Seed | 0.1.0 |
| 20 | Notes In | Notes In | Reseeds Walk, Sets Root, Passes Through, Key Picks Melody | Reseeds Walk | 0.2.0 |
| 21 | Hold Phrase | Hold | on / off | off | 0.2.0 |
| 22 | Motif Memory | Memory | 1 to 8 phrases | 1 | 0.2.0 |
| 23 | Accent | Accent | 0 to 100 | 0 | 0.2.0 |
| 24 | Swing | Swing | 0 to 75 % | 0 | 0.2.0 |

## Later (not planned; only built if asked)

- Factory presets.

## The panel

The "gold sections" look of Anamnesis 0.3.1 (`plugin/Source/Style.h` is a copy under Wanderline's namespace; only the panel size,
the title's position and the title text differ): black panel, gold hairline frames and flow lines, cream knob caps on black
skirts, blue lamps as the only colour, Space Grotesk with the title in Marcellus (SIL Open Font License, in `plugin/Fonts/`).
Designed at 840 x 668 units and scaled by the Zoom menu. The fixed artwork and the scale strip are stored pictures; at most 30 times
a second only what has changed is redrawn, and nothing while the window is closed.

## Checks run on every push (a failure turns the build red)

- **Unchanged from 0.1.0**: with the extras at their defaults the engine (and the plugin) sends exactly what a frozen copy of
  the 0.1.0 engine does (`engine/frozen010/`), over 1,200 runs with controls, transport, cycles, resets and bypass moving.
- **The extras**: Hold (loop, Stop and Play, saving), Memory, Accent, Swing (positions, no step lost or doubled while it
  moves, the cycle), Notes In (including that a key passed through and a melody note never share a pitch), and a second
  stuck-note fuzz of 400,000 blocks.
- **Engine tests**: the grid at every Rate, the first step at Play and at each cycle pass, a cycled run giving exactly the notes of
  a straight run at several block sizes, From Seed / Carry On, resets, the fold of fix 3, and a stuck-note fuzz of 600,000 blocks.
- **Script against engine** (`tools/parity/`): the script runs in a simulated Scripter with the same random numbers; every note,
  time, length and velocity is compared. 600 scenarios against the script exactly as it is (where the three fixes change nothing)
  and 1,500 against a copy with the three fixes patched in, with controls, transport, cycles, reseeds and Seed all moving.
- **Plugin-layer check** (`check/`): the control list and a saved project of every version; the plugin sends what the engine sends
  at the same samples at several sample rates and block sizes; other MIDI passes; Seed, On Play and Reseed through the plugin;
  automation of every control, stop, jump, cycle, reset, All Notes Off and bypass; two stuck-note fuzzes through the plugin; the
  panel (title at five zoom sizes measured in the drawn pixels, every text fits and none touches another, no controls overlap,
  stored pictures used, drawing cost). It uploads pictures of the panel.
- **macOS build**: universal binary (Apple Silicon and Intel), macOS 11, ad-hoc signed, the tests above again on Apple Silicon,
  Apple's `auval -v aumi Wndl Pdot` and pluginval at strictness 5 (AU and VST3), both required to pass, then the package.

## Where things are, and what came from where

| Folder | What it is | From |
|---|---|---|
| `engine/` | The melody, the transport grid, the extras and the note keeper. Plain C++. `frozen010/`: the 0.1.0 engine, for tests. | New: a line-by-line port of the script. Jump and cycle handling follows Fractal-Garden's approach. |
| `plugin/` | What Logic sees, the controls and the panel. | Set up as in Continuo; the look from Anamnesis; panel new. |
| `check/` | `WanderlineCheck`. | Continuo's pattern, new tests. |
| `tools/parity/` | Script against engine. | New. |
| `tools/scripter/` | The script. | Copied unchanged from Continuo. |
| `tools/install/` | The shared installer (unchanged) and INSTALL.txt. | Continuo. |
| `.github/workflows/` | The automatic build. | Continuo's, with auval and pluginval made required. |

## Getting the plugin

Actions tab, latest **build** run, **Artifacts**, **Wanderline-macOS**. Unzip and follow `INSTALL.txt`.

## Notes

- Test machines: M4 Mac mini (macOS Tahoe, Logic Pro 11.2.2) and an Intel Mac (macOS 12.7.8, Logic Pro 10.7.8).
- Signed ad-hoc only (no Apple Developer account), hence the Terminal line in INSTALL.txt.
- Fixed identifiers (never to be changed): name Wanderline, bundle id `com.particledots.wanderline`, manufacturer code `Pdot`,
  plugin code `Wndl`, AU type MIDI effect (`aumi`).
