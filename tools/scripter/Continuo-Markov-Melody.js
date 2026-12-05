/*
  MARKOV MELODIC GENERATOR v2 — Continuo edition — for Logic Pro's Scripter (MIDI FX)
  ------------------------------------------------------------------
  Put it BEFORE Continuo:   this script -> Continuo -> instrument

  This is your Markov Melodic Generator v2 with ONE change: a note keeper, so it can never leave a note hanging.
  The melody, the motifs, the phrases, the parameters and their order are exactly as before.

  What the note keeper does
    - Every note it sends is remembered with the beat it is due to end. The note-off is sent from that record,
      inside the block where it falls due (never queued far ahead, so nothing is lost when the transport changes).
    - Transport stop, a loop wrap, jumping the playhead, and "Run Script" all end every note that is still sounding.
    - If the same pitch is asked for while it is still sounding, the old note is ended first (never two on at once).

  --- original notes ---
  v1 was a pure random walk. v2 adds motif memory, phrase structure + cadence and variable note length.
  Playing a MIDI note into the plugin (or tapping "Reseed Walk") clears the motif memory and jumps to a fresh random
  position, so the very next phrase after a reseed is always freshly generated.
  Tuning starting points: Motif Probability ~50, Motif Variation ~25, Cadence Pull ~70, Phrase Rest 1-3 steps.
*/

var NeedsTimingInfo = true;

// ---- Scale definitions (semitone offsets from root) ----
// Order here must match the "Scale" valueStrings list below exactly.
var SCALES = [
    // Diatonic modes
    [0,2,4,5,7,9,11],          // Major (Ionian)
    [0,2,3,5,7,9,10],          // Dorian
    [0,1,3,5,7,8,10],          // Phrygian
    [0,2,4,6,7,9,11],          // Lydian
    [0,2,4,5,7,9,10],          // Mixolydian
    [0,2,3,5,7,8,10],          // Aeolian (Natural Minor)
    [0,1,3,5,6,8,10],          // Locrian
    // Harmonic / melodic minor family
    [0,2,3,5,7,8,11],          // Harmonic Minor
    [0,2,3,5,7,9,11],          // Melodic Minor (ascending)
    [0,2,4,5,7,8,11],          // Harmonic Major
    [0,2,3,6,7,8,11],          // Hungarian Minor
    [0,1,4,5,7,8,10],          // Phrygian Dominant
    [0,1,4,5,7,8,11],          // Double Harmonic (Byzantine)
    [0,1,3,5,7,8,11],          // Neapolitan Minor
    [0,1,3,5,7,9,11],          // Neapolitan Major
    [0,1,4,6,8,10,11],         // Enigmatic
    // Pentatonic / world scales
    [0,2,4,7,9],               // Major Pentatonic
    [0,3,5,7,10],              // Minor Pentatonic
    [0,3,5,6,7,10],            // Blues
    [0,2,3,7,8],               // Hirajoshi
    [0,1,5,7,10],              // In Sen
    [0,2,3,7,9],               // Kumoi
    [0,1,5,6,10],              // Iwato
    // Symmetric / esoteric
    [0,2,4,6,8,10],            // Whole Tone
    [0,2,3,5,6,8,9,11],        // Octatonic (Whole-Half)
    [0,1,3,4,6,7,9,10],        // Octatonic (Half-Whole)
    [0,2,4,6,9,10],            // Prometheus
    [0,1,2,3,4,5,6,7,8,9,10,11] // Chromatic
];

var RATE_BEATS = {
    0: 1,        // 1/4
    1: 0.5,      // 1/8
    2: (1/3),    // 1/8 triplet
    3: 0.25,     // 1/16
    4: (1/6),    // 1/16 triplet
    5: 0.125     // 1/32
};

// ---- Persistent state ----
var currentDegree = 0;
var degreeInitialized = false;

var mode = "READY";          // "READY" | "HOLDING_NOTE" | "RESTING"
var ticksRemaining = 0;
var phraseJustEnded = false;
var pendingRestTicks = 0;

var phraseQueue = [];        // notes still to play in the current phrase
var currentPhraseBuffer = [];// full copy of the phrase being played, for motif storage
var lastMotif = null;        // most recently completed phrase

var lastStepBeat = -1;
var prevBlockEndBeat = null;

// ---- NOTE KEEPER (the only addition) ----
var kept = {};               // pitch -> beat at which the note is due to end
var wasPlaying = false;

function keeperEndAll() {
    for (var p in kept) {
        var o = new NoteOff();
        o.pitch = +p;
        o.velocity = 0;
        o.send();
    }
    kept = {};
}

// Send every kept note that ends by `upTo` (inclusive), or strictly before it.
function keeperFlush(upTo, strictlyBefore) {
    var info = GetTimingInfo();
    for (var p in kept) {
        var due = strictlyBefore ? (kept[p] < upTo - 1e-9) : (kept[p] <= upTo + 1e-9);
        if (!due) continue;
        var o = new NoteOff();
        o.pitch = +p;
        o.velocity = 0;
        o.sendAtBeat(Math.max(Math.min(kept[p], upTo), info.blockStartBeat));
        delete kept[p];
    }
}

function keeperPlay(pitch, velocity, beat, endBeat) {
    if (kept[pitch] !== undefined) {              // still sounding: end it first, never two on at once
        var o = new NoteOff();
        o.pitch = pitch;
        o.velocity = 0;
        o.sendAtBeat(beat);
        delete kept[pitch];
    }
    var n = new NoteOn();
    n.pitch = pitch;
    n.velocity = velocity;
    n.sendAtBeat(beat);
    kept[pitch] = endBeat;
}

function Reset() {
    keeperEndAll();
    prevBlockEndBeat = null;
    lastStepBeat = -1;
}

// ---- UI ----
var PluginParameters = [
    {name:"Reseed Walk", type:"momentary", defaultValue:0},
    {name:"Root", type:"menu",
        valueStrings:["C","C#","D","D#","E","F","F#","G","G#","A","A#","B"],
        defaultValue:0},
    {name:"Scale", type:"menu",
        valueStrings:["Major (Ionian)","Dorian","Phrygian","Lydian","Mixolydian","Aeolian (Natural Minor)","Locrian",
            "Harmonic Minor","Melodic Minor","Harmonic Major","Hungarian Minor","Phrygian Dominant","Double Harmonic (Byzantine)","Neapolitan Minor","Neapolitan Major","Enigmatic",
            "Major Pentatonic","Minor Pentatonic","Blues","Hirajoshi","In Sen","Kumoi","Iwato",
            "Whole Tone","Octatonic (Whole-Half)","Octatonic (Half-Whole)","Prometheus","Chromatic"],
        defaultValue:0},
    {name:"Base Octave", type:"lin", minValue:1, maxValue:6, numberOfSteps:5, defaultValue:3},
    {name:"Octave Range", type:"lin", minValue:1, maxValue:3, numberOfSteps:2, defaultValue:2},
    {name:"Rate", type:"menu",
        valueStrings:["1/4","1/8","1/8T","1/16","1/16T","1/32"],
        defaultValue:3},
    {name:"Stability", type:"lin", minValue:0, maxValue:100, numberOfSteps:100, defaultValue:60},
    {name:"Phrase Length Min", type:"lin", minValue:2, maxValue:12, numberOfSteps:10, defaultValue:4},
    {name:"Phrase Length Max", type:"lin", minValue:2, maxValue:16, numberOfSteps:14, defaultValue:8},
    {name:"Cadence Pull", type:"lin", minValue:0, maxValue:100, numberOfSteps:100, defaultValue:70},
    {name:"Phrase Rest (steps)", type:"lin", minValue:0, maxValue:8, numberOfSteps:8, defaultValue:2},
    {name:"Motif Probability", type:"lin", minValue:0, maxValue:100, numberOfSteps:100, defaultValue:50},
    {name:"Motif Variation", type:"lin", minValue:0, maxValue:100, numberOfSteps:100, defaultValue:25},
    {name:"Note Length Variety", type:"lin", minValue:0, maxValue:100, numberOfSteps:100, defaultValue:40},
    {name:"Velocity Base", type:"lin", minValue:1, maxValue:127, numberOfSteps:126, defaultValue:90},
    {name:"Velocity Variance", type:"lin", minValue:0, maxValue:60, numberOfSteps:60, defaultValue:20},
    {name:"Gate %", type:"lin", minValue:10, maxValue:100, numberOfSteps:90, defaultValue:80}
];

function ParameterChanged(param, value) {
    if (param === 0 && value > 0) {
        reseedWalk();
    }
}

// Incoming notes reseed the walk (clears motif memory, jumps to a
// fresh random position) instead of passing through. To let played
// notes pass through untouched instead, replace the body of this
// function with: event.send();
function HandleMIDI(event) {
    if (event instanceof NoteOn) {
        reseedWalk();
    }
}

function reseedWalk() {
    var scale = SCALES[GetParameter("Scale")];
    var octaveRange = GetParameter("Octave Range");
    var range = scale.length * octaveRange;
    currentDegree = Math.floor(Math.random() * range);
    degreeInitialized = true;
    phraseQueue = [];
    currentPhraseBuffer = [];
    lastMotif = null;
    mode = "READY";
    ticksRemaining = 0;
    phraseJustEnded = false;
}

function pickStep(stabilityPct) {
    var s = stabilityPct / 100; // 0..1, higher = more stepwise
    var w1 = 0.50 + 0.40 * s;   // weight for a step of size 1
    var w2 = 0.30 - 0.15 * s;   // weight for a step of size 2
    var w3 = 0.20 - 0.15 * s;   // weight for a step of size 3
    var total = w1 + w2 + w3;
    var r = Math.random() * total;
    var mag;
    if (r < w1) mag = 1;
    else if (r < w1 + w2) mag = 2;
    else mag = 3;
    var dir = (Math.random() < 0.5) ? -1 : 1;
    return mag * dir;
}

function pickDuration(varietyPct) {
    var v = varietyPct / 100;
    var w1 = 1.0, w2 = v * 0.7, w3 = v * 0.4, w4 = v * 0.2;
    var total = w1 + w2 + w3 + w4;
    var r = Math.random() * total;
    if (r < w1) return 1;
    r -= w1; if (r < w2) return 2;
    r -= w2; if (r < w3) return 3;
    return 4;
}

function reflectDegree(deg, range) {
    if (range <= 0) return 0;
    var d = deg;
    var guard = 0;
    while ((d < 0 || d >= range) && guard < 20) {
        if (d < 0) d = -d;
        if (d >= range) d = (range - 1) - (d - (range - 1));
        guard++;
    }
    return Math.max(0, Math.min(range - 1, d));
}

function randomInt(a, b) {
    var lo = Math.min(a, b), hi = Math.max(a, b);
    return Math.floor(Math.random() * (hi - lo + 1)) + lo;
}

function degreeToNote(degree, scale, rootSemitone, baseOctave) {
    var len = scale.length;
    var octaveOffset = Math.floor(degree / len);
    var idx = ((degree % len) + len) % len;
    var note = rootSemitone + scale[idx] + 12 * (baseOctave + octaveOffset);
    if (note < 0) note = 0;
    if (note > 127) note = 127;
    return note;
}

function generateFreshPhrase(scale) {
    var octaveRange = GetParameter("Octave Range");
    var stability = GetParameter("Stability");
    var cadencePull = GetParameter("Cadence Pull");
    var lenMin = GetParameter("Phrase Length Min");
    var lenMax = GetParameter("Phrase Length Max");
    var durVariety = GetParameter("Note Length Variety");
    var len = scale.length;
    var range = len * octaveRange;

    if (!degreeInitialized) {
        currentDegree = Math.floor(range / 2);
        degreeInitialized = true;
    }

    var phraseLen = randomInt(lenMin, lenMax);
    var cadenceNotes = Math.min(2, phraseLen);
    var notes = [];
    var deg = currentDegree;

    for (var i = 0; i < phraseLen; i++) {
        var inCadenceZone = (i >= phraseLen - cadenceNotes);
        var step;
        if (inCadenceZone && Math.random() * 100 < cadencePull) {
            var target = Math.round(deg / len) * len;
            var diff = target - deg;
            step = (diff === 0) ? 0 : (diff > 0 ? Math.min(diff, 2) : Math.max(diff, -2));
        } else {
            step = pickStep(stability);
        }
        deg = reflectDegree(deg + step, range);
        notes.push({degree: deg, durationTicks: pickDuration(durVariety)});
    }
    return notes;
}

function varyMotif(motif, scale) {
    var octaveRange = GetParameter("Octave Range");
    var variation = GetParameter("Motif Variation");
    var durVariety = GetParameter("Note Length Variety");
    var len = scale.length;
    var range = len * octaveRange;

    var offset = 0;
    if (motif.length > 0) {
        var firstDeg = motif[0].degree;
        var k = Math.round((currentDegree - firstDeg) / len);
        offset = k * len;
    }

    var out = [];
    for (var i = 0; i < motif.length; i++) {
        var deg = motif[i].degree + offset;
        var dur = motif[i].durationTicks;
        if (Math.random() * 100 < variation) {
            deg += pickStep(50);
        }
        if (Math.random() * 100 < variation * 0.5) {
            dur = pickDuration(durVariety);
        }
        deg = reflectDegree(deg, range);
        out.push({degree: deg, durationTicks: dur});
    }
    return out;
}

function buildNewPhrase(scale) {
    var motifProb = GetParameter("Motif Probability");
    var useMotif = (lastMotif !== null && lastMotif.length > 0 && Math.random() * 100 < motifProb);
    phraseQueue = useMotif ? varyMotif(lastMotif, scale) : generateFreshPhrase(scale);
    currentPhraseBuffer = phraseQueue.slice();
}

function choosePhraseRestTicks() {
    var base = GetParameter("Phrase Rest (steps)");
    var jitter = (Math.random() < 0.3) ? 1 : 0;
    return Math.max(0, base + jitter);
}

function triggerNextNote(beat, stepLength) {
    var scale = SCALES[GetParameter("Scale")];
    var root = GetParameter("Root");
    var baseOctave = GetParameter("Base Octave");
    var velBase = GetParameter("Velocity Base");
    var velVar = GetParameter("Velocity Variance");
    var gatePct = GetParameter("Gate %");

    if (phraseQueue.length === 0) {
        if (currentPhraseBuffer.length > 0) {
            lastMotif = currentPhraseBuffer.slice();
        }
        buildNewPhrase(scale);
    }

    var noteEvent = phraseQueue.shift();
    currentDegree = noteEvent.degree;

    var pitch = degreeToNote(currentDegree, scale, root, baseOctave);
    var velocity = Math.round(velBase + (Math.random() * 2 - 1) * velVar);
    velocity = Math.max(1, Math.min(127, velocity));

    var holdBeats = noteEvent.durationTicks * stepLength;
    var gateLength = holdBeats * (gatePct / 100);
    keeperPlay(pitch, velocity, beat, beat + gateLength);     // note-on now, note-off from the record

    ticksRemaining = noteEvent.durationTicks;
    mode = "HOLDING_NOTE";

    if (phraseQueue.length === 0) {
        pendingRestTicks = choosePhraseRestTicks();
        phraseJustEnded = true;
    } else {
        phraseJustEnded = false;
    }
}

function scheduleStep(beat, stepLength) {
    if (mode === "HOLDING_NOTE" || mode === "RESTING") {
        ticksRemaining--;
        if (ticksRemaining <= 0) {
            if (mode === "HOLDING_NOTE" && phraseJustEnded) {
                mode = "RESTING";
                ticksRemaining = pendingRestTicks;
                phraseJustEnded = false;
                if (ticksRemaining <= 0) {
                    mode = "READY";
                }
            } else {
                mode = "READY";
            }
        }
    }
    if (mode === "READY") {
        triggerNextNote(beat, stepLength);
    }
}

function ProcessMIDI() {
    var timingInfo = GetTimingInfo();
    if (!timingInfo.playing) {
        if (wasPlaying) keeperEndAll();                       // transport stopped: end everything now
        wasPlaying = false;
        lastStepBeat = -1;
        prevBlockEndBeat = null;
        return;
    }
    wasPlaying = true;

    var stepLength = RATE_BEATS[GetParameter("Rate")];

    // Realign the grid on transport start, on a cycle wrap (playhead
    // jumps backward), or on a manual relocate — anything where the
    // playhead position isn't a direct continuation of the last block.
    var discontinuity = (prevBlockEndBeat === null) ||
        (Math.abs(timingInfo.blockStartBeat - prevBlockEndBeat) > stepLength);

    if (discontinuity) keeperEndAll();                        // loop wrap / locate: end everything now

    if (lastStepBeat < 0 || discontinuity) {
        lastStepBeat = Math.floor(timingInfo.blockStartBeat / stepLength) * stepLength;
    }

    var nextStep = lastStepBeat + stepLength;
    while (nextStep < timingInfo.blockEndBeat) {
        if (nextStep >= timingInfo.blockStartBeat) {
            keeperFlush(nextStep, false);                     // notes that end before this step
            scheduleStep(nextStep, stepLength);
        }
        lastStepBeat = nextStep;
        nextStep += stepLength;
    }
    keeperFlush(timingInfo.blockEndBeat, true);               // notes that end inside this block

    prevBlockEndBeat = timingInfo.blockEndBeat;
}
