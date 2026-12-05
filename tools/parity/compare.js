// Script against engine: every note, time, length and velocity, over many seeds and settings.
//   node tools/parity/compare.js <path to wl_replay>
// Part A: the script EXACTLY as it is, against the engine, wherever the approved fixes change nothing (playback starting
//         between steps, Rate / Scale / Octave Range fixed while playing, no cycle).
// Part B: the script with the three approved fixes patched in (tools/parity/script.js), against the engine, with
//         everything moving: Rate and Scale changes, starts on the beat, stops, jumps, cycles, reseeds, Seed changes.
const { execFileSync } = require ('child_process');
const { load } = require ('./script.js');
const replay = process.argv[2];
if (! replay) { console.error ('usage: node compare.js <wl_replay>'); process.exit (2); }

const NAMES = ['Root', 'Scale', 'Base Octave', 'Octave Range', 'Rate', 'Stability', 'Phrase Length Min', 'Phrase Length Max',
    'Cadence Pull', 'Phrase Rest (steps)', 'Motif Probability', 'Motif Variation', 'Note Length Variety', 'Velocity Base',
    'Velocity Variance', 'Gate %'];
const RANGE = [[0, 11], [0, 27], [1, 6], [1, 3], [0, 5], [0, 100], [2, 12], [2, 16], [0, 100], [0, 8], [0, 100], [0, 100], [0, 100], [1, 127], [0, 60], [10, 100]];
const DEFAULTS = [0, 0, 3, 2, 3, 60, 4, 8, 70, 2, 50, 25, 40, 90, 20, 80];

let g = 20261205;
const rnd = () => { g = (g * 1664525 + 1013904223) >>> 0; return g / 4294967296; };
const int = (a, b) => a + Math.floor (rnd() * (b - a + 1));
const anyValue = i => { const r = rnd(); return r < 0.08 ? RANGE[i][0] : r < 0.16 ? RANGE[i][1] : int (RANGE[i][0], RANGE[i][1]); };

function scenario (index, fixed)
{
    const values = index % 20 === 0 ? DEFAULTS.slice() : RANGE.map ((_, i) => anyValue (i));
    const [bpm, sr] = [[120, 48000], [100, 44100], [90, 48000], [150, 48000]][int (0, 3)];
    const perSample = bpm / 60 / sr;
    const perBeat = Math.round (sr * 60 / bpm);
    let seed = int (1, 9999);
    const fromSeed = rnd() < 0.5;
    const script = load (fixed);
    script.restart (seed);
    const loop = fixed && rnd() < 0.4;
    const loopStart = int (0, 3) * 4, loopEnd = loopStart + int (1, 3) * (rnd() < 0.5 ? 1 : 4);
    // a position (in samples) that is not on a step, for part A; any position, often exactly on a beat, for part B
    const position = () => fixed ? (rnd() < 0.6 ? int (0, 16) * perBeat : int (0, 16 * perBeat)) : int (0, 16) * perBeat + 60 + int (0, 300);
    let pos = loop ? loopStart * perBeat : position();
    let playing = true, was = false;
    const lines = [], expected = [];
    const blocks = 700;
    for (let b = 0; b < blocks; ++b)
    {
        // controls move
        if (rnd() < 0.04)
        {
            const i = int (0, 15);
            if (fixed || ! [1, 3, 4].includes (i)) values[i] = anyValue (i);
        }
        if (fixed && rnd() < 0.003) seed = int (1, 9999), script.restart (seed);
        // transport
        if (b > 0 && rnd() < (playing ? 0.006 : 0.25)) { playing = ! playing; if (playing && rnd() < 0.7) pos = loop ? loopStart * perBeat : position(); }
        else if (b > 0 && playing && ! loop && rnd() < 0.006) { const to = position(); if (Math.abs (to - pos) > 2 * perBeat) pos = to; }
        let n = [1, 16, 64, 128, 256, 512, 1024, 4096][int (0, 7)];
        if (rnd() < 0.5) n = int (1, 6000);
        if (loop && playing && pos < loopEnd * perBeat && pos + n > loopEnd * perBeat) n = loopEnd * perBeat - pos;   // Logic splits the block
        // Part A: no block ends (so none starts) on or within a millisecond or so of a step. There the unchanged script's
        // rounding decides which block gets a note, and a Play press just after a step is fix 1's business (part B).
        const near = x => { const r = (x * 24) % perBeat; return r < 960 || perBeat - r < 960; };
        if (! fixed) while (near (pos + n)) ++n;
        const reseeds = rnd() < 0.008 ? 1 : 0;

        NAMES.forEach ((name, i) => script.params[name] = values[i]);
        if (playing && ! was && fromSeed) script.restart (seed);
        if (reseeds) (rnd() < 0.5 ? script.reseed() : script.playNote());
        const ppq = pos * perSample;
        const first = script.out.length;
        script.block (playing, ppq + 1, ppq + n * perSample + 1);
        for (const e of script.out.slice (first)) expected.push ({ block: b, beat: e.beat - 1, on: e.on, pitch: e.pitch, velocity: e.on ? e.velocity : 0 });

        lines.push (['B', playing ? 1 : 0, ppq.toPrecision (17), bpm, sr, n, loop ? 1 : 0, loopStart, loopEnd, reseeds, ...values, seed, fromSeed ? 1 : 0].join (' '));
        was = playing;
        if (playing) { pos += n; if (loop && pos === loopEnd * perBeat) pos = loopStart * perBeat; }
    }
    lines.push ('E');
    return { lines, expected, info: `seed ${seed} bpm ${bpm} loop ${loop} fromSeed ${fromSeed}` };
}

const order = (a, b) => a.block - b.block || a.beat - b.beat || a.on - b.on || a.pitch - b.pitch;
const tidy = list => list.slice().sort ((a, b) => a.block - b.block || (Math.abs (a.beat - b.beat) > 1e-6 ? a.beat - b.beat : (a.on - b.on || a.pitch - b.pitch)));

let failed = 0, totalNotes = 0;
for (const [label, fixed, count] of [['A (script unchanged)', false, 600], ['B (script with the approved fixes)', true, 1500]])
{
    const all = [];
    for (let i = 0; i < count; ++i) all.push (scenario (i, fixed));
    const output = execFileSync (replay, { input: all.map (s => s.lines.join ('\n')).join ('\n') + '\n', maxBuffer: 1 << 29 }).toString().split ('\n');
    let at = 0, ok = 0, notes = 0;
    all.forEach ((s, i) => {
        const got = [];
        for (; at < output.length && output[at] !== 'E'; ++at)
        {
            if (! output[at]) continue;
            const [block, beat, on, pitch, velocity] = output[at].split (' ').map (Number);
            got.push ({ block, beat, on: !! on, pitch, velocity });
        }
        ++at;
        const e = tidy (s.expected), a = tidy (got);
        let bad = e.length !== a.length ? Math.min (e.length, a.length) : -1;
        for (let j = 0; j < Math.min (e.length, a.length); ++j)
            if (e[j].block !== a[j].block || e[j].on !== a[j].on || e[j].pitch !== a[j].pitch || e[j].velocity !== a[j].velocity || Math.abs (e[j].beat - a[j].beat) > 1e-6) { bad = j; break; }
        notes += e.filter (x => x.on).length;
        if (bad < 0) ++ok;
        else if (++failed <= 5) console.log (`FAIL ${label} scenario ${i} (${s.info}) at event ${bad}: script ${JSON.stringify (e[bad])} engine ${JSON.stringify (a[bad])} (${e.length} / ${a.length} events)`);
    });
    totalNotes += notes;
    console.log (`parity ${label}: ${ok} of ${count} scenarios identical, ${notes} notes compared`);
    if (notes < count * 20) { console.log ('FAIL: too few notes compared'); ++failed; }
}
console.log (`parity: ${totalNotes} notes, ${failed} scenarios different`);
process.exit (failed ? 1 : 0);
