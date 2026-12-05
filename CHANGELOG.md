# Changelog

## 0.2.0 — milestone 2 (built and tested in Logic 2026-12-05)

- Logic test result (Bryn, Intel Mac with macOS 12.7.8 and Logic 10.7.8): all seven test steps "works as described".
  CI run 47580828773, all jobs passed.
- Notes In: Reseeds Walk (as before), Sets Root, Passes Through, Key Picks Melody.
- Hold: repeats the current phrase; it survives Stop and Play and is saved with the project.
- Motif Memory (1 to 8 phrases), Accent and Swing (not at 1/8T).
- The panel: the five controls work; the line under the phrase says Held, From N phrases back and Melody of key; knobs that do
  nothing at the moment are dimmed.
- Defaults play exactly as 0.1.0, checked against a frozen copy of its engine. No control renamed, reordered or re-ranged.
- A key arriving at the very moment of bypass is now passed on after the melody's notes have ended, not before.
- README: the list of Rate choices in the control table was wrong (it showed 1/16D and left out 1/32); the plugin was right.

## 0.1.0 — milestone 1 (built and tested in Logic 2026-12-05)

- Logic test result (Bryn, M4 Mac mini with Logic 11.2.2 and Intel Mac with Logic 10.7.8): all seven test steps worked, the
  same on both Macs as far as he could tell: load and panel, start on Play, same melody for the same Seed, cycle, no stuck notes
  or drift with controls, playhead moves and bypass, keys played in, resize, save and reopen. CI (run 47573230218): script
  comparison 237,454 notes with none different, engine tests 926,534 checks, plugin-layer check 410,914 checks, auval succeeded
  (aumi), pluginval level 5 passed (AU and VST3).

- First build: Markov Melodic Generator v2 as an AU MIDI effect (and VST3), universal binary, macOS 11 or newer.
- The script's whole behaviour, 17 controls and 28 scales, with a seeded random generator, a Seed control and On Play.
- Fixed (approved): the first step at Play and at each cycle pass is played; changing Rate keeps the beat; a smaller Scale or
  Range mid-phrase no longer leaps above the range.
- The panel, and the complete list of 24 controls (milestone 2's five are dimmed).
