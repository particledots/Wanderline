// A simulated Logic Scripter for the Markov melody script, with song position (sendAtBeat, GetTimingInfo) and the same
// seeded random numbers as the plugin.
//
// The script file is tools/scripter/Continuo-Markov-Melody.js, an unchanged copy from the Continuo repo. For the approved
// bug fixes a COPY of its text is patched here, in memory; every patch below must find its place or the check fails.
const fs = require ('fs'), vm = require ('vm'), path = require ('path');
const FILE = path.join (__dirname, '..', 'scripter', 'Continuo-Markov-Melody.js');

// Approved fix 3: a queued note outside the current range is folded back into it.
const FOLD_OLD = '    currentDegree = noteEvent.degree;\n';
const FOLD_NEW = '    currentDegree = noteEvent.degree;\n' +
    '    if (currentDegree < 0 || currentDegree >= scale.length * GetParameter("Octave Range"))\n' +
    '        currentDegree = reflectDegree(currentDegree, scale.length * GetParameter("Octave Range"));\n';

// Approved fixes 1 and 2: the grid is counted from the start of the song, the step at the start of playback or of a cycle
// is played, and a change of Rate stays on the grid. (Scripter beats start at 1; song position starts at 0.)
const GRID = `
var lastBoundary = 0;
function ProcessMIDI() {
    var timingInfo = GetTimingInfo();
    if (!timingInfo.playing) {
        if (wasPlaying) keeperEndAll();
        wasPlaying = false;
        prevBlockEndBeat = null;
        return;
    }
    wasPlaying = true;
    var stepLength = RATE_BEATS[GetParameter("Rate")];
    var start = timingInfo.blockStartBeat - 1, end = timingInfo.blockEndBeat - 1;
    var discontinuity = (prevBlockEndBeat === null) || (Math.abs(timingInfo.blockStartBeat - prevBlockEndBeat) > 0.02);
    var k;
    if (discontinuity) {
        keeperEndAll();
        k = Math.ceil((start - 0.001) / stepLength);
        lastBoundary = (k - 1) * stepLength;
    } else {
        k = Math.max(Math.ceil((start - 0.02) / stepLength), Math.floor((lastBoundary + 1e-7) / stepLength) + 1);
    }
    for (; k * stepLength < end - 1e-7; k++) {
        keeperFlush(k * stepLength + 1, false);
        scheduleStep(k * stepLength + 1, stepLength);
        lastBoundary = k * stepLength;
    }
    keeperFlush(timingInfo.blockEndBeat, true);
    prevBlockEndBeat = timingInfo.blockEndBeat;
}
`;

// What On Play = From Seed and the Seed control do: the script's state as freshly loaded.
const RESTART = `
function __restart() {
    currentDegree = 0; degreeInitialized = false; mode = "READY"; ticksRemaining = 0; phraseJustEnded = false;
    pendingRestTicks = 0; phraseQueue = []; currentPhraseBuffer = []; lastMotif = null;
}
`;

function source (fixed)
{
    let text = fs.readFileSync (FILE, 'utf8').replace (/\r\n/g, '\n');
    if (fixed)
    {
        if (text.split (FOLD_OLD).length !== 2) throw new Error ('patch place for fix 3 not found exactly once');
        text = text.replace (FOLD_OLD, FOLD_NEW);
        const at = text.indexOf ('function ProcessMIDI()');
        if (at < 0) throw new Error ('ProcessMIDI not found');
        text = text.slice (0, at) + GRID;
    }
    return text + RESTART;
}

function load (fixed)
{
    let rng = 1, info = { playing: false, blockStartBeat: 1, blockEndBeat: 1 };
    const random = () => {
        rng = (rng + 0x6D2B79F5) >>> 0;
        let t = rng;
        t = Math.imul (t ^ (t >>> 15), t | 1);
        t ^= t + Math.imul (t ^ (t >>> 7), t | 61);
        return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
    };
    const out = [];
    class Event {
        constructor (o) { this.pitch = o ? o.pitch : 60; this.velocity = o ? o.velocity : 100; }
        send () { out.push ({ beat: info.blockStartBeat, on: this instanceof NoteOn, pitch: this.pitch, velocity: this.velocity }); }
        // an event asked for before the current block starts is delivered at its start
        sendAtBeat (b) { out.push ({ beat: Math.max (b, info.blockStartBeat), on: this instanceof NoteOn, pitch: this.pitch, velocity: this.velocity }); }
    }
    class NoteOn extends Event {}
    class NoteOff extends Event {}
    const ctx = { NoteOn, NoteOff, Math: Object.create (Math), GetTimingInfo: () => info };
    ctx.Math.random = random;
    vm.createContext (ctx);
    vm.runInContext (source (fixed), ctx);
    const params = {};
    for (const p of ctx.PluginParameters) params[p.name] = p.defaultValue;
    ctx.GetParameter = n => params[n];
    return {
        ctx, params, out,
        restart (seed) { ctx.__restart(); rng = seed >>> 0; },
        reseed () { ctx.ParameterChanged (0, 1); ctx.ParameterChanged (0, 0); },
        playNote () { ctx.HandleMIDI (new NoteOn()); },
        block (playing, start, end) { info = { playing, blockStartBeat: start, blockEndBeat: end }; ctx.ProcessMIDI(); },
    };
}
module.exports = { load };
