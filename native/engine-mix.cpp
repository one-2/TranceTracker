// One block of audio: the queue drain, the two note triggers, every voice's mix, the buses and the
// master — processAudioBlock, and processLiveBlock, the live entry every backend calls.
#include "audio-engine.h"
#include "engine-voice-ops.h"
#include "effects/primitives/finite.h"
#include "mods/mod-runner.h"
#include "vendor/tsf/tsf.h"    // TSF API declarations only — TSF_IMPLEMENTATION lives in soundfont-voice.cpp
#include <cstdint>
#include <cstring>

namespace {
// A meter's running peak. Not fmaxf, which without -ffast-math is a libm call, per sample here;
// a NaN is ignored the same way.
inline float peak_hold(float peak, float x) {
    x = fabsf(x);
    return x > peak ? x : peak;
}
}  // namespace

// Scale an interleaved stereo buffer by a gain moving linearly from `from`, reaching `to` on the
// last frame.
static inline void applyGainRamp(float* buf, int frames, float from, float to) {
    for (int i = 0; i < frames; i++) {
        const float g = from + (to - from) * (float)(i + 1) / (float)frames;
        buf[i * 2]     *= g;
        buf[i * 2 + 1] *= g;
    }
}

// A note's own PSL / PBN / vibrato, set after its trigger has reset the pitch state. Both rates are
// already per frame.
template <typename V>
static inline void startNotePitchFx(V& v, const ScheduledNote& note) {
    if (fabsf(note.pslInitialOffset) > 0.001f && note.pslDuration > 0.0f) {
        v.pitchOffset      = note.pslInitialOffset;
        v.pitchSlideTarget = 0.0f;
        v.pitchSlideRate   = -note.pslInitialOffset / fmaxf(1.0f, note.pslDuration);
        v.pitchSliding     = true;
    }
    // Exactly 0 is "no PBN": a rate is per FRAME, so any threshold would drop a slow byte.
    if (note.pbnRate != 0.0f) {
        v.pitchSlideRate   = note.pbnRate;
        v.pitchSlideTarget = (note.pbnRate > 0) ? 127.0f : -127.0f;
        v.pitchSliding     = true;
    }
    if (note.vibratoDepth > 0.01f) {
        v.vibratoSpeed  = note.vibratoSpeed;
        v.vibratoDepth  = note.vibratoDepth;
        v.vibratoActive = true;
    }
}

// LEG's pitch on a voice that goes on: `from` = semitones off the new note where the old one sounds
// now, slid home over the note's legatoFrames, or dropped at once. The row's own PBN or vibrato
// takes over as on any note; without one, a running vibrato carries on.
template <typename V>
static inline void legatoPitchFx(V& v, float from, const ScheduledNote& note) {
    v.pitchOffset      = 0.0f;
    v.pitchSlideTarget = 0.0f;
    v.pitchSlideRate   = 0.0f;
    v.pitchSliding     = false;
    if (note.legatoFrames > 0.0f && fabsf(from) > 0.001f) {
        v.pitchOffset    = from;
        v.pitchSlideRate = -from / note.legatoFrames;
        v.pitchSliding   = true;
    }
    if (note.pbnRate != 0.0f) {
        v.pitchSlideRate   = note.pbnRate;
        v.pitchSlideTarget = (note.pbnRate > 0) ? 127.0f : -127.0f;
        v.pitchSliding     = true;
    }
    if (note.vibratoDepth > 0.01f) {
        v.vibratoSpeed  = note.vibratoSpeed;
        v.vibratoDepth  = note.vibratoDepth;
        v.vibratoActive = true;
    }
}

// A SoundFont note onto its track's MIDI channel of the shared tsf* handle, at `frame` inside the
// current block. Audio thread only; tsf_load_memory() never runs here.
void AudioEngine::triggerSoundfontNote(const ScheduledNote& note, int frame, int64_t currentFrame,
                                       float sampleRate) {
    const int t = note.trackId;
    if (t < 0 || t >= SF_VOICE_COUNT || note.sfSlot < 0 || note.sfSlot >= MAX_SOUNDFONTS) {
        LOGT("🎹 SF DROPPED: sfSlot=%d track=%d (out of range)", note.sfSlot, note.trackId);
        return;
    }
    // ⚠️ The handle is not tested here: the UI thread can null it at any moment. `armNote` reads it
    // under the slot's lock and says whether the note is worth setting up.
    SoundfontVoice& sv = sfVoices[t];
    // LEG: the key stays down, and the wheel takes the channel to the new note.
    if (note.legatoFrames >= 0.0f && sv.holdsNote(note.sampleId, note.sfSlot)) {
        const float shift = (float)(note.midiNote - sv.rootNote);
        legatoPitchFx(sv, sv.legatoShift + sv.pitchOffset - shift, note);
        sv.legatoShift = shift;
        // A CHD on the row reshapes a sounding chord, key by key; without one it moves as a whole.
        if (note.noteOn.chordCount > 0 && sv.chordKeyCount > 0)
            sv.legatoChord(note.noteOn.chord, std::min<int>(note.noteOn.chordCount, songcore::CHORD_MAX_NOTES),
                           note.legatoFrames);
        return;
    }
    // ⚠️ Read before `armNote`, which sets both: is a note still sounding here, and is this the block's
    // first arm? A second one replaces the first, which never sounded.
    const bool wasSounding = sv.isActive;
    const bool firstArm    = !sv.hasArmedNote;
    // The instrument's ADSR override — by instrument id, since two instruments can share a handle.
    int eAtk = -1, eDec = -1, eSus = -1, eRel = -1;
    if (note.sampleId >= 0 && note.sampleId < 256) {
        const SfEnvOverride& eo = sfEnvOverrides[note.sampleId];
        eAtk = eo.atk; eDec = eo.dec; eSus = eo.sus; eRel = eo.rel;
    }
    if (!sv.armNote(note.sfSlot, note.midiNote, note.midiVelocity,
                    note.volume, note.pan, note.sfBank, note.sfPreset, t,
                    eAtk, eDec, eSus, eRel)) {
        LOGT("🎹 SF DROPPED: sfSlot=%d track=%d (handle not loaded)",
             note.sfSlot, note.trackId);
        return;     // …and the voice keeps whatever it was already playing
    }
    // A chord: every key on the channel, at one note's power in all (÷√n).
    int chordSemis[songcore::CHORD_MAX_NOTES] = {}, chordWait[songcore::CHORD_MAX_NOTES] = {};
    const int chordCount = std::min<int>(note.noteOn.chordCount, songcore::CHORD_MAX_NOTES);
    for (int k = 0; k < chordCount; ++k) {
        chordSemis[k] = note.noteOn.chord[k];
        chordWait[k]  = (int)(note.noteOn.strumOrder[k] * note.noteOn.strumStep);
    }
    const float chordGain = 1.0f / sqrtf((float)sv.armChord(chordSemis, chordWait, chordCount));
    trackOnsetFrame[t] = note.targetFrame;   // the authored frame: a late note still pairs with its VTR
    // Mono per track across voice types: an SF note fades a sampler note still sounding here, and
    // the sampler trigger does the reverse. Only after armNote said yes.
    for (int v = 0; v < MAX_VOICES; v++) {
        if (voices[v].trackId == t && voices[v].isActive && !voices[v].isFadingOut) {
            voices[v].stealFadeOut();
        }
    }
    sv.isReleasingOnly = false;
    sv.resetPitchState();
    sv.detuneSemitones = note.detuneSemitones;  // after the reset
    sv.startDelayFrames = frame;
    sv.instrId = note.sampleId;

    // A TIC in the table's last row overrides the instrument's tic rate, per FX column.
    int effectiveTicRates[TABLE_LANES];
    effectiveTicRatesFor(note.tableId, note.tableTicRate, effectiveTicRates);
    // ⚠️ `armNote` has not touched the lanes: they are still the previous note's.
    int sfStartRows[TABLE_LANES];
    tableStartRows(note, wasSounding && sv.tableId >= 0 && sv.tableId == note.tableId ? sv.lanes : nullptr,
                   effectiveTicRates, sfStartRows);
    sv.resetTableState(note.tableId, effectiveTicRates,
                       note.noteOctave, note.notePitch, sfStartRows);
    sv.modSourceValues[MOD_SRC_KEYTRACK] = (float)((note.noteOctave + 1) * 12 + note.notePitch - 60) / 12.0f;
    sv.modSourceValues[MOD_SRC_VELOCITY] = note.midiVelocity / 127.0f;

    // Only valid when sampleId >= 0 (phrase playback); previews pass -1.
    static const InstrumentParams kNoInstrument{};
    const bool haveInstrument = note.sampleId >= 0 && note.sampleId < 256;
    const InstrumentParams& ip = haveInstrument ? instrumentParams[note.sampleId] : kNoInstrument;
    if (haveInstrument) {
        initVoiceModSlots(sv, note.sampleId, currentFrame, sampleRate);
    } else {
        for (int m = 0; m < 4; m++) sv.voiceMods[m] = VoiceModSlot{};
    }
    // The note this one cuts finishes through the chain it had; this one starts on a clean one.
    if (firstArm) {
        sv.cutting = wasSounding;
        if (wasSounding) {
            sv.cutChain = sv.chain;
            sv.cutChain.filter.snapshotCoeffs();   // it holds where the last piece left it
        }
    }
    sv.chain.reset(sampleRate, /*sounding=*/sv.cutting);
    sv.chain.filter.setParams(ip.filterType, ip.filterCut, ip.filterRes, ip.filterDrive,
                              sampleRate);
    sv.chain.filter.snapshotCoeffs();   // or the first piece would ramp from the reset defaults
    sv.chain.drive.setDrive(ip.drive);
    sv.chain.crush.setParams(ip.crush, ip.downsample);
    if (ip.eqActive) {
        for (int i = 0; i < 3; i++) {
            sv.chain.eq.setBand(i, ip.eqBands[i].type, ip.eqBands[i].freqHz, ip.eqBands[i].gainDb,
                                ip.eqBands[i].q);
        }
    }
    voiceSetSends(sv, ip);

    sv.params.setBase(PARAM_VOL,   note.volume * chordGain);
    sv.params.setBase(PARAM_PAN,   note.pan);
    sv.params.setBase(PARAM_PITCH, 0.0f);
    // What the setters and the per-piece recompute read.
    sv.params.setBase(PARAM_FILTER_CUT, (float)ip.filterCut);
    sv.params.setBase(PARAM_FILTER_RES, (float)ip.filterRes);
    sv.params.setBase(PARAM_DRIVE,      (float)ip.drive);
    sv.params.setBase(PARAM_CRUSH,      (float)ip.crush);
    sv.params.setBase(PARAM_DOWNSAMPLE, (float)ip.downsample);
    sv.params.resetMods();
    memset(sv.modSourceValues,  0, sizeof(sv.modSourceValues));
    memset(sv.modDestValues,    0, sizeof(sv.modDestValues));
    memset(sv.prevModDestValues,0, sizeof(sv.prevModDestValues));
    sv.modSourceValues[MOD_SRC_TABLE_VOL]  = 1.0f;
    sv.modSourceValues[MOD_SRC_PHRASE_VOL] = note.phraseVolume;
    const float initVol = note.volume * chordGain;
    sv.modDestValues[PARAM_VOL]           = initVol;
    sv.prevModDestValues[PARAM_VOL]       = initVol;
    sv.modDestValues[PARAM_INSTR_VOL]     = note.phraseVolume;
    sv.prevModDestValues[PARAM_INSTR_VOL] = note.phraseVolume;
    startNotePitchFx(sv, note);
    applyTableCarry(sv, note.carry, sampleRate);
    LOGT("🎹 SF FIRE: slot=%d track/ch=%d bank=%d preset=%d midi=%d vel=%d vol=%.2f",
         note.sfSlot, t, note.sfBank, note.sfPreset,
         note.midiNote, note.midiVelocity, note.volume);
}

// A sampler note into the voice pool, at `frame` inside the current block. Audio thread only.
// LEG on the sampler: the voice holding this instrument's note on the track takes the new pitch and
// goes on — playhead, envelopes, table and chain untouched. False when there is none. A slice is
// another sound, never a legato.
bool AudioEngine::legatoSamplerNote(const ScheduledNote& note) {
    // On a virtual-analog instrument a PSL note is a slide too: the envelopes go on.
    const bool va = note.isSynth && songcore::program_va_engine(note.synthType) >= 0;
    const bool psl = va && note.pslDuration > 0.0f;
    if ((note.legatoFrames < 0.0f && !psl) || note.endPointOverride >= 0 || note.baseFrequency <= 0.0f)
        return false;
    if (note.isSynth && note.synthType == songcore::PROGRAM_BOOM) return false;   // a drum hit is new
    for (int i = 0; i < MAX_VOICES; i++) {
        Voice& v = voices[i];
        if (v.trackId != note.trackId || v.lane != note.noteOn.lane || !v.holdsNote() || v.instrId != note.sampleId ||
            v.isSynth != note.isSynth || v.playbackRate <= 0.0f)
            continue;
        // The lowest note is in the rate. A CHD on the row reshapes a sounding chord, note by note;
        // without one the chord moves as a whole.
        const songcore::NoteOnPayload& on = note.noteOn;
        const bool reshape = on.chordCount > 0 && v.chordExtra > 0;
        const int  low     = reshape ? on.chord[0] : v.chordLow;
        const float rate = note.frequency / note.baseFrequency * powf(2.0f, (float)low / 12.0f);
        legatoPitchFx(v, v.pitchOffset + v.chordBend + 12.0f * log2f(v.playbackRate / rate), note);
        v.chordBend = v.chordBendTo = v.chordBendRate = 0.0f;
        if (reshape) v.legatoChord(on.chord, std::min<int>(on.chordCount, 1 + Voice::CHORD_EXTRA), note.legatoFrames);
        v.chordLow         = low;
        v.playbackRate     = rate;
        v.basePlaybackRate = rate;
        v.baseFrequency    = note.baseFrequency;
        v.noteOctave = std::max(0, std::min(note.noteOctave, 9));
        v.notePitch  = std::max(0, std::min(note.notePitch, 11));
        v.noteKeytrack = (float)((v.noteOctave + 1) * 12 + v.notePitch - 60) / 12.0f;
        v.modSourceValues[MOD_SRC_KEYTRACK] = v.noteKeytrack;
        if (psl) startNotePitchFx(v, note);
        if (v.va) {
            const float unit = std::sqrt(std::max(note.volume, 0.0f));
            v.vaVelocity = std::clamp((int)std::lround(unit * 127.0f), 1, 127);
            v.vaNote     = 60.0f + 12.0f * log2f(fmaxf(rate, 1.0e-6f)) + v.pitchOffset;
            for (int k = 0; k <= v.chordExtra; ++k)
                if (!(v.vaPending >> k & 1)) v.vaOf(k)->noteOn(v.vaTunedNote(k), v.vaVelocity, true);
        }
        return true;
    }
    return false;
}

void AudioEngine::triggerSamplerNote(const ScheduledNote& note, int frame, int64_t currentFrame,
                                     float sampleRate) {
    if (legatoSamplerNote(note)) return;
    // ⚠️ Read before the fade-out below: only a voice still running THIS table hands its rows on — a
    // chain can give the track a different one.
    const TableLane* liveLanes = nullptr;
    for (int v = 0; v < MAX_VOICES; v++) {
        if (voices[v].trackId == note.trackId && voices[v].lane == note.noteOn.lane && voices[v].isActive
            && !voices[v].isFadingOut && voices[v].tableId >= 0 && voices[v].tableId == note.tableId)
            liveLanes = voices[v].lanes;
    }

    // A note with no sample behind it must not touch the track (a preview of an empty slot). A synth
    // makes its own.
    const bool haveSample = note.sampleId >= 0 && note.sampleId < 256 && (note.isSynth || samples[note.sampleId]);

    // A MACRO note on the model still sounding here carries its wave on (carryMacroVoice).
    const bool isMacro = note.isSynth && note.synthType == songcore::PROGRAM_MACRO;
    const int  model   = isMacro && note.sampleId >= 0 && note.sampleId < songcore::PROGRAM_SLOTS
                             ? programs[note.sampleId].program.macroModel : -1;
    MacroCarry carry;
    for (int v = 0; isMacro && v < MAX_VOICES; v++) {
        const Voice& old = voices[v];
        if (old.trackId == note.trackId && old.lane == note.noteOn.lane && old.isActive && !old.isFadingOut &&
            old.isSynth && old.synthType == songcore::PROGRAM_MACRO && old.macroModel == model) {
            carry = MacroCarry{v, old.macroDcIn, old.macroDcOut};
            break;
        }
    }

    // Read before the fade-out below, as above.
    bool vaSounding = false;
    for (int v = 0; note.isSynth && v < MAX_VOICES; v++) {
        const Voice& old = voices[v];
        if (old.trackId == note.trackId && old.lane == note.noteOn.lane && old.isActive && !old.isFadingOut &&
            old.isSynth && old.synthType == note.synthType && old.va)
            vaSounding = true;
    }

    // A drum note takes over what the track's last one of the same machine still rings: read before the
    // fade-out below, and copied, as the new note may land on the same slot.
    const bool drumNote = note.isSynth && note.synthType == songcore::PROGRAM_BOOM;
    synth::drums::State drumCarry;
    bool drumCarried = false;
    for (int v = 0; drumNote && v < MAX_VOICES; v++) {
        const Voice& old = voices[v];
        if (old.trackId == note.trackId && old.lane == note.noteOn.lane && old.isActive && !old.isFadingOut &&
            old.isSynth && old.synthType == note.synthType && old.instrId == note.sampleId) {
            drumCarry = old.drum;
            drumCarried = true;
            break;
        }
    }

    // A virtual-analog note goes on in the voice the last one sounds on, where it can.
    const int runOn = haveSample ? vaRunningSlot(note) : -1;

    // Mono per track: whatever is playing here fades from the new note's own frame.
    for (int v = 0; haveSample && v < MAX_VOICES; v++) {
        if (v != runOn && voices[v].trackId == note.trackId && voices[v].lane == note.noteOn.lane &&
            voices[v].isActive && !voices[v].isFadingOut) {
            voices[v].stealFadeOut(frame);
        }
    }

    // The slot. TRACK_VOICES is the audition's alone, so it sounds over 8 held track notes. A note on
    // its own lane takes from the samplers' slots; a table's other notes have eight more for tails.
    const bool audition = note.trackId == PREVIEW_LANE;
    const bool ownLane  = note.noteOn.lane > 0 && !isMacro &&
                         !(note.isSynth && songcore::program_va_engine(note.synthType) >= 0);
    const bool table = tableVoices.load(std::memory_order_relaxed);
    const auto usable = [&](int v) {
        if (ownLane) return v >= SYNTH_VOICES;
        if (audition) return v <= TRACK_VOICES;
        return v < TRACK_VOICES || (table && v > TRACK_VOICES && v < SYNTH_VOICES);
    };
    // A free one first, so the faded voice's tail plays out…
    int targetSlot = runOn >= 0 ? runOn : audition && !voices[TRACK_VOICES].isActive ? TRACK_VOICES : -1;
    for (int v = 0; targetSlot == -1 && v < MAX_VOICES; v++) {
        if (usable(v) && !voices[v].isActive) targetSlot = v;
    }

    // …else this track's own fading voice (trackId survives startFadeOut for this)…
    for (int v = 0; targetSlot == -1 && v < MAX_VOICES; v++) {
        if (usable(v) && voices[v].trackId == note.trackId && voices[v].isFadingOut) targetSlot = v;
    }

    // …else any fading voice: a ~1 ms click beats silence.
    for (int v = 0; targetSlot == -1 && v < MAX_VOICES; v++) {
        if (usable(v) && voices[v].isFadingOut) {
            targetSlot = v;
            LOGT("⚠️ Voice pool tight: preempting fading slot %d for track %d", v, note.trackId);
        }
    }

    if (targetSlot != -1) {
        int v = targetSlot;
        if (haveSample) {
            // Mono per track across voice types: an SF note still sounding here gets a note-off,
            // so its release plays out.
            if (note.noteOn.lane == 0 && note.trackId >= 0 && note.trackId < SF_VOICE_COUNT &&
                sfVoices[note.trackId].isActive && !sfVoices[note.trackId].isReleasingOnly) {
                sfVoices[note.trackId].noteOffAt(frame);
            }
            float rate = note.frequency / note.baseFrequency;
            const songcore::NoteOnPayload& on = note.noteOn;
            const int vaEngine = note.isSynth ? songcore::program_va_engine(note.synthType) : -1;
            const bool vaNote = vaEngine >= 0;
            // A monophonic virtual-analog engine plays the row's own note, without the chord.
            const bool oneNote = vaNote && !synth::va::engine(vaEngine).chords;
            const int chordCount = oneNote || drumNote ? 0 : std::min<int>(on.chordCount, 1 + Voice::CHORD_EXTRA);
            int chordSemis[1 + Voice::CHORD_EXTRA] = {};
            int strumWait[1 + Voice::CHORD_EXTRA] = {};
            for (int k = 0; k < chordCount; ++k) {
                chordSemis[k] = on.chord[k];
                strumWait[k]  = (int)(on.strumOrder[k] * on.strumStep);
            }

            // A TIC in the table's last row overrides the instrument's tic rate, per FX column.
            int effectiveTicRates[TABLE_LANES];
            effectiveTicRatesFor(note.tableId, note.tableTicRate, effectiveTicRates);

            int startRows[TABLE_LANES];
            tableStartRows(note, liveLanes, effectiveTicRates, startRows);

            // The generation BEFORE the buffers: the UI bumps it after storing them, so a
            // mismatch here can only make the mix end the voice, never read a stale pointer.
            const uint32_t gen = sampleGen[note.sampleId].load();
            const bool synthNote = note.isSynth;
            // Velocity goes INTO the instrument. An FM patch that answers it itself (a DX7's operator
            // sensitivities) takes it there and plays at full level; everything else answers with
            // loudness. Instrument VOL is apart from it either way (phraseVolume).
            const bool patchVelocity = vaNote || drumNote || (synthNote && note.synthType == songcore::PROGRAM_FM &&
                                       songcore::fm_takes_velocity(instrumentParams[note.sampleId].synth.fm));
            // `volume` is the velocity squared.
            const float unit = std::sqrt(std::max(note.volume, 0.0f));
            // Read before trigger(): what the engines that run on are playing.
            const bool runsOn = runOn >= 0;
            const int  runNotes = runsOn ? voices[v].chordExtra + 1 : 0;
            float runNote[1 + Voice::CHORD_EXTRA] = {};
            for (int k = 0; k < runNotes; ++k) {
                const bool waiting = k < voices[v].vaRunNotes && (voices[v].vaPending >> k & 1);
                runNote[k] = waiting ? voices[v].vaRunNote[k] : voices[v].vaNoteOf(k);
            }
            voices[v].trigger(synthNote ? nullptr : samples[note.sampleId].load(),
                              synthNote ? nullptr : samplesRight[note.sampleId].load(),
                              synthNote ? 0 : sampleLengths[note.sampleId].load(),
                              note.trackId, rate, note.baseFrequency,
                              patchVelocity ? 1.0f : note.volume, note.phraseVolume, note.pan,
                              instrumentParams[note.sampleId],
                              sampleRate, note.startPointOverride, note.endPointOverride,
                              note.sliceStartFrame, note.sliceEndFrame,
                              note.tableId, effectiveTicRates, note.noteOctave, note.notePitch, startRows,
                              runsOn);
            voices[v].isSynth   = synthNote;
            voices[v].synthType = note.synthType;
            // The mods' VELOCITY source is the note's either way.
            voices[v].noteVelocity = note.volume;
            voices[v].modSourceValues[MOD_SRC_VELOCITY] = unit;
            voices[v].fm.velocity = std::clamp((int)std::lround(unit * 127.0f), 1, 127);
            voices[v].synthDone = false;
            if (synthNote) {
                voices[v].loopMode = 0;   // the loop is the sample's
                voices[v].fm.start();
                if (note.synthType == songcore::PROGRAM_MACRO) startMacroVoice(v, note, /*fresh=*/carry.from != v);
            }
            voices[v].setChord(chordSemis, chordCount, strumWait);
            voices[v].instrId = note.sampleId;
            voices[v].lane = note.noteOn.lane;
            voices[v].sampleGen = gen;
            voices[v].faderHeld = false;
            if (note.trackId >= 0 && note.trackId < SF_VOICE_COUNT) trackOnsetFrame[note.trackId] = note.targetFrame;
            // A voice that runs on sounds from the block's start: the last note up to `frame`.
            voices[v].startDelayFrames = runsOn ? 0 : frame;
            voices[v].vaRunNotes = runNotes;
            voices[v].vaLead = frame;
            std::copy(std::begin(runNote), std::end(runNote), voices[v].vaRunNote);

            startNotePitchFx(voices[v], note);
            initVoiceModSlots(voices[v], note.sampleId, currentFrame, sampleRate);
            applyTableCarry(voices[v], note.carry, sampleRate);
            if (isMacro && carry.from >= 0) carryMacroVoice(v, carry, frame, rate);
            if (vaNote) startVaVoice(v, note, vaSounding);
            if (drumNote) startDrumVoice(v, note, drumCarried ? &drumCarry : nullptr, frame);

            LOGT("🎵 Triggered note at frame %lld: sample=%d, track=%d, rate=%.3f, vol=%.4f, pan=%.2f, startOverride=%d, table=%d, tic=%d, oct=%d, pitch=%d, startRow=%d",
                 (long long)currentFrame, note.sampleId, note.trackId, rate, note.volume, note.pan, note.startPointOverride,
                 note.tableId, effectiveTicRates[0], note.noteOctave, note.notePitch, startRows[0]);
        } else {
            if (note.sampleId < 0 || note.sampleId >= 256) {
                LOGT("❌ Invalid sampleId=%d for note at frame %lld", note.sampleId, (long long)currentFrame);
            } else {
                LOGT("❌ Sample %d not loaded! Note at frame %lld cannot play", note.sampleId, (long long)currentFrame);
            }
        }
    } else {
        LOGT("⚠️ No free voice (all fully active) for note at frame %lld, sample=%d", (long long)currentFrame, note.sampleId);
    }
}

// A MACRO note replacing one on the same model that still sounds: started afresh, an oscillator
// begins wherever its wave starts, mid-swing against the old one fading, and that thumps. So the new
// note takes over the old one's oscillators and DC blocker, runs them on to its own first frame, and
// fades in over exactly the old one's fade-out: the same wave throughout, at a steady level.
// ⚠️ After the mods are set up: the run-on reads TIMBRE and COLOR through them.
void AudioEngine::carryMacroVoice(int v, const MacroCarry& carry, int frame, float rate) {
    Voice& voice = voices[v];
    macroBank->carry(v, carry.from);
    // The old voice has not mixed this block yet: its oscillators are where it starts, `frame` behind.
    // The strum starts at the note's own frame: the run-on neither spends it nor waits for it.
    if (frame > 0) {
        int wait[1 + Voice::CHORD_EXTRA];
        std::copy(std::begin(voice.chordWait), std::end(voice.chordWait), wait);
        std::fill(std::begin(voice.chordWait), std::end(voice.chordWait), -DECLICK_SAMPLES);
        renderMacroSource(voice, synthBuf, frame, rate, voice.chordExtra > 0, (float)getSampleRate());
        std::copy(std::begin(wait), std::end(wait), voice.chordWait);
    }
    voice.macroDcIn  = carry.dcIn;
    voice.macroDcOut = carry.dcOut;
    voice.fadeIn.start(0.0f, 1.0f, KILL_FADE_SAMPLES);   // = the stolen voice's stealFadeOut
}

// Frames [from, to) of a rendered stereo buffer through a chain, its filter ramping across them.
static void runChain(InstrumentChain& chain, float* buf, int from, int to) {
    if (from < to && chain.idle()) {   // as mixSamplerPiece: nothing on, nothing to run
        chain.touch();
        return;
    }
    const int frames = to - from;
    for (int i = from; i < to; i++) {
        chain.filter.setInterpolatedCoeffs((float)(i - from + 1) / (float)frames);
        chain.processStereo(buf[i * 2], buf[i * 2 + 1]);
    }
}

// What the fader makes of a send, `post` of the way from PRE (1, untouched) to POST (the fader).
static inline float sendFader(float fader, float post) { return 1.0f + (fader - 1.0f) * post; }

// Frames [from, to) of a SoundFont voice's send tap under its track fader, ramped across the whole block
// as addDry ramps it. A PRE track's samples are not touched.
static void fadeSend(float* buf, int from, int to, float fStart, float fEnd, float postStart, float postEnd,
                     int numFrames) {
    if (postStart == 0.0f && postEnd == 0.0f) return;
    for (int i = from; i < to; i++) {
        const float at = (float)(i + 1) / (float)numFrames;
        const float g  = sendFader(fStart + (fEnd - fStart) * at, postStart + (postEnd - postStart) * at);
        buf[i * 2]     *= g;
        buf[i * 2 + 1] *= g;
    }
}

// Frames [from, to) of what feeds the sends, added onto the dry buffer through the instrument's VOL
// (ramped across these frames) and the track fader (across the whole block).
// ⚠️ Both on the rendered samples, not on the TSF channel: a channel volume is one value per render
// call, a staircase.
static void addDry(const float* buf, float* dry, int from, int to, float gFrom, float gTo,
                   float fStart, float fEnd, int numFrames) {
    const int frames = to - from;
    for (int i = from; i < to; i++) {
        const float g = (gFrom + (gTo - gFrom) * (float)(i - from + 1) / (float)frames) *
                        (fStart + (fEnd - fStart) * (float)(i + 1) / (float)numFrames);
        dry[i * 2]     += buf[i * 2] * g;
        dry[i * 2 + 1] += buf[i * 2 + 1] * g;
    }
}

// The louder side's peak of an interleaved stereo buffer.
static inline float buffer_peak(const float* buf, int numFrames) {
    float peak = 0.0f;
    for (int i = 0; i < numFrames * 2; i++) peak = peak_hold(peak, buf[i]);
    return peak;
}

// What drive is on has before its fader: the voice after its VOL and pan. Returns its peak.
template <typename V>
float AudioEngine::deskAdd(V& v, int lane, const float* buf, int from, int to, const BlockMix& b) {
    DeskChannel& d = deskChannels[b.desk[lane]];
    const int    c = b.desk[lane];
    int       extra[songcore::BUS_EXTRA_COUNT];
    const int extraCount = audibleBusSends(v.busSend, extra);
    const bool toReverb = v.reverbSend.audible(), toDelay = v.delaySend.audible();
    d.fed[songcore::BUS_REV] |= toReverb;
    d.fed[songcore::BUS_DEL] |= toDelay;
    for (int e = 0; e < extraCount; e++) d.fed[songcore::BUS_EXTRA_FIRST + extra[e]] = true;
    float peak = 0.0f;
    for (int i = from; i < to; i++) {
        const float at = (float)(i + 1) / (float)b.numFrames;
        const float gain = (b.gateStart[lane] + (b.gateEnd[lane] - b.gateStart[lane]) * at) *
                           (b.deskShareStart[lane] + (b.deskShareEnd[lane] - b.deskShareStart[lane]) * at);
        const float l = buf[i * 2] * gain, r = buf[i * 2 + 1] * gain;
        d.l[i] += l;
        d.r[i] += r;
        peak = peak_hold(peak_hold(peak, l), r);
        const float weight = fabsf(l) + fabsf(r);
        d.weight[i] += weight;
        // A POST send follows the channel's fader, as the direct path's follows the track's.
        const float fader = b.deskFaderStart[c] + (b.deskFaderEnd[c] - b.deskFaderStart[c]) * at;
        const float post  = b.postStart[lane] + (b.postEnd[lane] - b.postStart[lane]) * at;
        const float sent  = weight * sendFader(fader, post);
        if (toReverb) d.level[songcore::BUS_REV][i] += sent * v.reverbSend.next();
        if (toDelay) d.level[songcore::BUS_DEL][i] += sent * v.delaySend.next();
        for (int e = 0; e < extraCount; e++)
            d.level[songcore::BUS_EXTRA_FIRST + extra[e]][i] += sent * v.busSend[extra[e]].next();
    }
    return peak;
}

// A driven channel's sends, one bus at a time.
void AudioEngine::sendDesk(int channel, int numFrames) {
    DeskChannel& d = deskChannels[channel];
    // A silent channel adds nothing and no voice moves its held levels.
    if (all_zero(d.l, numFrames) && all_zero(d.r, numFrames) && all_zero(d.weight, numFrames)) return;
    for (int s = 0; s < songcore::BUS_COUNT; s++) {
        // No voice asked for it and nothing is held: skipping the other buses saves (MEASURED).
        if (!d.fed[s] && d.held[s] == 0.0f) continue;
        float* inL = nullptr;
        float* inR = nullptr;
        busInputs(s, inL, inR);
        float held = d.held[s];
        for (int i = 0; i < numFrames; i++) {
            if (d.weight[i] > 0.0f) held = d.level[s][i] / d.weight[i];
            if (held <= 0.0f || !inL) continue;
            inL[i] += d.l[i] * held;
            inR[i] += d.r[i] * held;
        }
        d.held[s] = held;
    }
}

// Every driven channel: the stage, then the fader onto the mix, and the sends off the driven sound.
void AudioEngine::mixDesk(const BlockMix& b) {
    const int  numFrames = b.numFrames;
    const bool toSends   = stemsMode == 0 || stemsMode >= 9;
    for (int c = 0; c < SF_VOICE_COUNT; c++) {
        DeskChannel& d = deskChannels[c];
        d.drive.process(d.l, d.r, numFrames);   // off: nothing, but its next turn glides
        if (b.desk[c] != c) continue;
        if (c < 8) runInsert(c, d.l, d.r, numFrames);
        const bool toOutput = stemsMode == 0 || c == stemsMode - 1;
        float peakL = 0.0f, peakR = 0.0f;
        for (int i = 0; i < numFrames; i++) {
            const float at    = (float)(i + 1) / (float)numFrames;
            const float fader = b.deskFaderStart[c] + (b.deskFaderEnd[c] - b.deskFaderStart[c]) * at;
            const float l = d.l[i] * fader, r = d.r[i] * fader;
            if (toOutput) {
                b.output[i * 2]     += l;
                b.output[i * 2 + 1] += r;
            }
            peakL = peak_hold(peakL, l);
            peakR = peak_hold(peakR, r);
            if (b.octaWanted) {
                trackWaveAccumL[c][i] += l;
                trackWaveAccumR[c][i] += r;
            }
        }
        if (toSends) sendDesk(c, numFrames);
        if (b.octaWanted && (peakL > 0.0f || peakR > 0.0f)) trackWasActive[c] = true;
        // Every track of the channel meters the channel.
        for (int t = 0; t < 8; t++) {
            if (b.desk[t] != c) continue;
            framePeaksPerTrackL[t] = fmaxf(framePeaksPerTrackL[t], peakL);
            framePeaksPerTrackR[t] = fmaxf(framePeaksPerTrackR[t], peakR);
        }
    }
}

// One track's chained stereo buffers onto the bus, once per block: the mute gate and the
// transport-stop ramp on both, the sends from `send` (before the instrument's VOL; a POST track's has
// had the fader already),
// the output, meters and scopes from `dry`. Returns the louder of the two's peak, so a note heard
// only through its sends is not taken for silent; `stopFadeDone` is set when the stop ramp reached
// zero inside this block.
template <typename V>
float AudioEngine::mixTrackBuffer(V& v, int t, float* send, float* buf, const BlockMix& c, bool& stopFadeDone) {
    // ⚠️ The mute gate and the stop ramp ride here, per sample: below the chain, so a stop cannot
    // slam a filter still ringing, and above the send tap, so the sends are fed the faded signal
    // and not a waveform cut mid-cycle.
    // An open gate is × 1.0 on every sample: skipped, 8 % of a block of 8 SoundFont voices (x86-64).
    // A driven lane takes its mute in deskAdd; here it has the stop ramp only.
    const bool  desk      = c.desk[t] >= 0;
    const float gateFrom  = desk ? 1.0f : c.gateStart[t];
    const float gateTo    = desk ? 1.0f : c.gateEnd[t];
    const bool  open      = gateFrom == 1.0f && gateTo == 1.0f && !v.stopFade.moving() && !stopFadeDone;
    const int gated = open ? 0 : c.numFrames;
    for (int i = 0; i < gated; i++) {
        const float lerp_t = (float)(i + 1) / (float)c.numFrames;
        float gate = gateFrom + (gateTo - gateFrom) * lerp_t;
        if (v.stopFade.moving()) {
            if (i >= v.stopFadeStartFrame) {   // a ramp dispatched mid-block waits for its frame
                gate *= v.stopFade.next();
                if (!v.stopFade.moving()) stopFadeDone = true;
            }
        } else if (stopFadeDone) {
            gate = 0.0f;   // the ramp ended inside this block; the rest of it is silence
        }
        buf[i * 2]     *= gate;
        buf[i * 2 + 1] *= gate;
        send[i * 2]     *= gate;
        send[i * 2 + 1] *= gate;
    }

    // The channel meters, scopes and sends it in mixDesk. The send buffer's peak still counts: a note
    // heard only through a PRE send is not silent.
    if (desk) return fmaxf(deskAdd(v, t, buf, 0, c.numFrames, c), buffer_peak(send, c.numFrames));

    float sendPeak = 0.0f;
    const bool toSends = stemsMode == 0 || stemsMode >= 9;
    int        extra[songcore::BUS_EXTRA_COUNT];
    const int  extraCount = toSends ? audibleBusSends(v.busSend, extra) : 0;
    if (toSends && (v.reverbSend.audible() || v.delaySend.audible() || extraCount > 0)) {
        for (int i = 0; i < c.numFrames; i++) {
            const float rev = v.reverbSend.next(), dly = v.delaySend.next();
            const float l = send[i * 2], r = send[i * 2 + 1];
            revSendBufL[i] += l * rev;
            revSendBufR[i] += r * rev;
            dlySendBufL[i] += l * dly;
            dlySendBufR[i] += r * dly;
            for (int e = 0; e < extraCount; e++) {
                FxBus& bus = *blockBus_[extra[e]];
                const float level = v.busSend[extra[e]].next();
                bus.inL[i] += l * level;
                bus.inR[i] += r * level;
            }
            sendPeak = peak_hold(peak_hold(sendPeak, l), r);
        }
    }

    float trackPeakL = 0.0f, trackPeakR = 0.0f;
    if (c.octaWanted) trackWasActive[t] = true;
    for (int i = 0; i < c.numFrames; i++) {
        float outL = buf[i * 2];
        float outR = buf[i * 2 + 1];
        // Pre-master: mixMaster applies the master fader and scales the meters and scopes by it.
        trackPeakL = peak_hold(trackPeakL, outL);
        trackPeakR = peak_hold(trackPeakR, outR);
        if (stemsMode == 0 || t == stemsMode - 1) {
            c.output[i * 2]     += outL;
            c.output[i * 2 + 1] += outR;
        }
        if (c.octaWanted) {
            trackWaveAccumL[t][i] += outL;
            trackWaveAccumR[t][i] += outR;
        }
        if (c.monitoredInstrId >= 0 && v.instrId == c.monitoredInstrId) {
            instrSpectrumTempL[i] += 0.5f * (outL + outR);
        }
    }
    if (t < 8) {  // mixer meters cover song tracks only, not the preview lane
        framePeaksPerTrackL[t] = fmaxf(framePeaksPerTrackL[t], trackPeakL);
        framePeaksPerTrackR[t] = fmaxf(framePeaksPerTrackR[t], trackPeakR);
    }
    return fmaxf(fmaxf(trackPeakL, trackPeakR), sendPeak);
}

// ALL audio DSP lives here: processLiveBlock (live) and renderOffline (WAV export) are thin
// wrappers, and no processing is ever added to them.
// ⚠️ The stages' order is the behaviour: each reads what the ones above it left, in `BlockMix`.
void AudioEngine::processAudioBlock(float* output, int numFrames, int channelCount, float sampleRate) {
    // Stereo only: the SoundFont pass and the buses index [i*2]. One silent block rather than a
    // write past a mono buffer.
    if (channelCount != 2) return;
    // ⚠️ The per-block scratch is PROCESS_SUBBLOCK long, and a larger block would also resolve
    // events too coarsely. Both wrappers chunk at that size.
    if (numFrames > PROCESS_SUBBLOCK) return;

    // What waitForAudioBlockBoundary() watches: while set, a SoundFont handle this block loaded may
    // still be in use (seq_cst on both sides — see the wait). On the way out, whichever return is
    // taken, the block also publishes what the screen reads of the voices.
    struct InBlock {
        AudioEngine& e;
        explicit InBlock(AudioEngine& en) : e(en) { e.audioInBlock.store(true); }
        ~InBlock() {
            e.publishVoiceView();
            e.audioBlocksDone.fetch_add(1);
            e.audioInBlock.store(false);
        }
    } inBlock(*this);

    BlockMix b;
    b.output       = output;
    b.numFrames    = numFrames;
    b.channelCount = channelCount;
    b.sampleRate   = sampleRate;

    syncFxBuses();
    walkMixerRamps(b);
    clearBlockScratch(b);
    takeQueuedWork(b);
    dispatchEvents(b);
    mixSamplerVoices(b);
    mixSoundfontVoices(b);
    mixDesk(b);
    carryFadesToNextBlock();
    captureTrackScopes(b);
    mixBuses(b);
    mixMaster(b);

    globalFrameCounter.store(b.startFrame + numFrames, std::memory_order_relaxed);
}

// The mixer's faders and mute gates, once per block: each one's value at the block's first and last
// frame, which the mix stages interpolate per sample. The targets are atomics the UI thread writes.
void AudioEngine::walkMixerRamps(BlockMix& b) {
    b.offlineRender = isOfflineRendering.load(std::memory_order_relaxed);
    const bool offlineRender = b.offlineRender;

    // ⚠️ Each is a PAIR (first frame, last) — the mute its own ramp, not folded into the fader — read
    // at two sites: the sampler's per-sample gain and the SoundFont buffer post-chain. An export snaps
    // them, so a muted track starts silent — all but a fader the song itself is moving.

    // How far each may move in this block — per full swing, so a glide lasts the same time whatever
    // the block size. The fader's is also read by the VTR/VMV arms in applyParamUpdate.
    b.faderStep = (float)b.numFrames / (float)FADER_GLIDE_SAMPLES;
    const float faderStep = b.faderStep;
    {
        const float gateStep = (float)b.numFrames / (float)MUTE_GATE_SAMPLES;
        // One walk for every fader, gate and return level in the mixer (glide.h). `ramp` is the member
        // that remembers where it got to; start/end bracket this block.
        const auto walk = [&](float& ramp, float target, float step, bool snap, float& start, float& end) {
            if (offlineRender && snap) ramp = target;
            start = ramp;
            end = ramp = glide_toward(ramp, target, step);
        };
        const auto walk_gate = [&](float& gate, bool muted, float& start, float& end) {
            walk(gate, muted ? 0.0f : 1.0f, gateStep, true, start, end);
        };
        const auto walk_fader = [&](float& ramp, float target, bool& songMove, float& start, float& end) {
            walk(ramp, target, faderStep, !songMove, start, end);
            if (ramp == target) songMove = false;
        };
        for (int t = 0; t < 8; t++) {
            walk_fader(trackVolRamp[t], trackVolumes[t].load(std::memory_order_relaxed), trackVolSongMove[t],
                       b.trackVolStart[t], b.trackVolEnd[t]);
            walk_gate(trackGate[t], trackMuted[t].load(std::memory_order_relaxed), b.gateStart[t], b.gateEnd[t]);
            walk(trackPostRamp[t], trackSendPost[t].load(std::memory_order_relaxed) ? 1.0f : 0.0f, faderStep, true,
                 b.postStart[t], b.postEnd[t]);
        }
        walk_gate(revReturnGate,   revReturnMuted.load(std::memory_order_relaxed),   b.revGateStart, b.revGateEnd);
        walk_gate(delayReturnGate, delayReturnMuted.load(std::memory_order_relaxed), b.dlyGateStart, b.dlyGateEnd);
        walk_gate(dryGate,         dryMuted.load(std::memory_order_relaxed),         b.dryGateStart, b.dryGateEnd);
        walk_fader(masterVolRamp, masterVolume.load(std::memory_order_relaxed), masterVolSongMove,
                   b.masterVolStart, b.masterVolEnd);
        // The returns' WET and the delay's feed into the reverb, at a fader's pace.
        walk(reverbReturnRamp,  reverbReturnGain.load(std::memory_order_relaxed),  faderStep, true,
             b.revReturnStart, b.revReturnEnd);
        walk(delayReturnRamp,   delayReturnGain.load(std::memory_order_relaxed),   faderStep, true,
             b.dlyReturnStart, b.dlyReturnEnd);
        walk(delayToReverbRamp, delayToReverbSend.load(std::memory_order_relaxed), faderStep, true,
             b.dlyToRevStart, b.dlyToRevEnd);
        for (int k = 0; k < songcore::BUS_EXTRA_COUNT; k++) {
            walk_gate(fxGate_[k], fxMuted_[k].load(std::memory_order_relaxed), b.fxGateStart[k], b.fxGateEnd[k]);
            walk(fxReturnRamp_[k], fxReturnGain_[k].load(std::memory_order_relaxed), faderStep, true,
                 b.fxReturnStart[k], b.fxReturnEnd[k]);
        }
        for (int i = 0; i < songcore::BUS_COUNT; i++)
            for (int j = 0; j < songcore::BUS_COUNT; j++)
                walk(busSendRamp_[i][j], routing_.level[i][j] / 255.0f, faderStep, true,
                     b.busSendStart[i][j], b.busSendEnd[i][j]);
        // PAN is a balance: the far side goes down, the near side stays as it is.
        for (int s = 0; s <= songcore::BUS_COUNT; s++) {
            const int   knob = stripPanKnob_[s].load(std::memory_order_relaxed);
            const float cut[2] = {knob > 0 ? knob / 127.0f : 0.0f, knob < 0 ? knob / -128.0f : 0.0f};
            for (int side = 0; side < 2; side++)
                walk(stripPanCut_[s][side], cut[side], faderStep, true, b.panCutStart[s][side], b.panCutEnd[s][side]);
        }
        for (int i = 0; i < songcore::BUS_COUNT; i++)
            walk(stripPostRamp_[i], stripPost_[i].load(std::memory_order_relaxed) ? 1.0f : 0.0f, faderStep, true,
                 b.busPostStart[i], b.busPostEnd[i]);
        for (Voice& v : voices)          if (v.faderHeld)  v.faderHeldStart  = v.faderHeldEnd;
        for (SoundfontVoice& v : sfVoices) if (v.faderHeld) v.faderHeldStart = v.faderHeldEnd;
        b.previewTrack    = previewLaneTrack.load(std::memory_order_relaxed);
    }
    // The preview lane borrows the fader and the gate of the channel the audition came from; -1
    // (no origin) keeps both at 1. ⚠️ After the walk, not in the setter: that is what makes it the
    // live fader, so a VTR or a mixer move reaches the audition.
    const int previewTrack = b.previewTrack;
    b.previewBorrows = (previewTrack >= 0 && previewTrack < 8);
    b.trackVolStart[PREVIEW_LANE] = b.previewBorrows ? b.trackVolStart[previewTrack] : 1.0f;
    b.trackVolEnd[PREVIEW_LANE]   = b.previewBorrows ? b.trackVolEnd[previewTrack]   : 1.0f;
    b.gateStart[PREVIEW_LANE]     = b.previewBorrows ? b.gateStart[previewTrack]     : 1.0f;
    b.gateEnd[PREVIEW_LANE]       = b.previewBorrows ? b.gateEnd[previewTrack]       : 1.0f;
    b.postStart[PREVIEW_LANE]     = b.previewBorrows ? b.postStart[previewTrack]     : 0.0f;
    b.postEnd[PREVIEW_LANE]       = b.previewBorrows ? b.postEnd[previewTrack]       : 0.0f;
    walkDeskDrives(b);
}

// Which channel each lane is summed into, and every DRIVE's new value. After the faders' walk.
void AudioEngine::walkDeskDrives(BlockMix& b) {
    int head[8];   // the channel of each track: the first track of its group
    for (int t = 0; t < 8; t++) {
        const int group = trackDriveGroup[t].load(std::memory_order_relaxed);
        head[t] = t;
        // A track's stem is the track alone, so it has its own stage.
        for (int u = 0; group > 0 && (stemsMode == 0 || stemsMode > 8) && u < t; u++)
            if (trackDriveGroup[u].load(std::memory_order_relaxed) == group) {
                head[t] = u;
                break;
            }
    }
    for (int c = 0; c < SF_VOICE_COUNT; c++) {
        int drive = 0;
        if (c < 8) {
            if (head[c] == c) drive = trackDrive[c].load(std::memory_order_relaxed);
        } else if (b.previewBorrows) {
            drive = trackDrive[head[b.previewTrack]].load(std::memory_order_relaxed);
        }
        deskChannels[c].drive.setDrive(drive);
        b.deskFaderStart[c] = c < 8 ? 0.0f : b.trackVolStart[c];
        b.deskFaderEnd[c]   = c < 8 ? 0.0f : b.trackVolEnd[c];
    }
    for (int t = 0; t < 8; t++) {
        const int c = head[t];
        b.deskFaderStart[c] = std::max(b.deskFaderStart[c], b.trackVolStart[t]);
        b.deskFaderEnd[c]   = std::max(b.deskFaderEnd[c], b.trackVolEnd[t]);
    }
    for (int lane = 0; lane < SF_VOICE_COUNT; lane++) {
        const int c = lane < 8 ? head[lane] : lane;
        // A channel with a box is summed as a driven one is; the preview lane has none.
        b.desk[lane] = deskChannels[c].drive.active() || (c < 8 && blockInsert_[c]) ? c : -1;
        const float fs = b.deskFaderStart[c], fe = b.deskFaderEnd[c];
        b.deskShareStart[lane] = fs > 0.0f ? b.trackVolStart[lane] / fs : 1.0f;
        b.deskShareEnd[lane]   = fe > 0.0f ? b.trackVolEnd[lane] / fe : 1.0f;
    }
    for (int i = 0; i < songcore::BUS_COUNT; i++) deskBus[i].setDrive(busDrive[i].load(std::memory_order_relaxed));
    deskMaster.setDrive(masterDrive.load(std::memory_order_relaxed));
}

// The meters, the send buses and the visualizer accumulators, zeroed for this block. The
// visualizers are skipped when nobody is watching (CAPTURE_IDLE_MS) or during an export.
void AudioEngine::clearBlockScratch(BlockMix& b) {
    for (int t = 0; t < 8; t++) { framePeaksPerTrackL[t] = 0.0f; framePeaksPerTrackR[t] = 0.0f; }
    frameSendPeakRevL = frameSendPeakRevR = frameSendPeakDelL = frameSendPeakDelR = 0.0f;

    const int64_t nowMsec       = nowMs();
    b.octaWanted     = !b.offlineRender && (nowMsec - lastTrackWaveformReadMs.load(std::memory_order_relaxed)) < CAPTURE_IDLE_MS;
    b.spectrumWanted = !b.offlineRender && (nowMsec - lastSpectrumReadMs.load(std::memory_order_relaxed))      < CAPTURE_IDLE_MS;
    const size_t frameBytes     = (size_t)b.numFrames * sizeof(float);

    memset(revSendBufL, 0, frameBytes); memset(revSendBufR, 0, frameBytes);
    memset(dlySendBufL, 0, frameBytes); memset(dlySendBufR, 0, frameBytes);
    for (int k = 0; k < songcore::BUS_EXTRA_COUNT; k++) {
        frameFxPeakL_[k] = frameFxPeakR_[k] = 0.0f;
        if (FxBus* bus = blockBus_[k]) {
            memset(bus->inL, 0, frameBytes);
            memset(bus->inR, 0, frameBytes);
        }
    }

    // The OCTA accumulators (64 KB+) only while OCTA is shown.
    memset(trackWasActive, 0, sizeof(trackWasActive));
    if (b.octaWanted) {
        for (int t = 0; t < TRACK_WAVEFORM_COUNT; t++) {
            memset(trackWaveAccumL[t], 0, frameBytes);
            memset(trackWaveAccumR[t], 0, frameBytes);
        }
    }

    for (int lane = 0; lane < SF_VOICE_COUNT; lane++) {
        if (b.desk[lane] != lane) continue;   // a channel is numbered by its first lane
        DeskChannel& d = deskChannels[lane];
        memset(d.l, 0, frameBytes);
        memset(d.r, 0, frameBytes);
        memset(d.weight, 0, frameBytes);
        for (auto& level : d.level) memset(level, 0, frameBytes);
        std::fill(std::begin(d.fed), std::end(d.fed), false);
    }

    // One instrument's spectrum, only while the EQ screen is monitoring it.
    b.monitoredInstrId = instrSpectrumInstrId.load(std::memory_order_relaxed);
    if (b.monitoredInstrId >= 0) memset(instrSpectrumTempL, 0, frameBytes);
}

// Everything the other threads handed over since the last block: the three event queues (drained
// ONCE, one lock each, into reusable batches that dispatchEvents walks with zero locking), the
// transport's stop and restart requests, a live key's bytes, and the staged instrument and bus data.
void AudioEngine::takeQueuedWork(BlockMix& b) {
    noteBatch.clear(); killBatch.clear(); paramBatch.clear();
    b.startFrame = globalFrameCounter.load(std::memory_order_relaxed);
    const int64_t blockStartFrame = b.startFrame;
    const int64_t blockEnd = blockStartFrame + b.numFrames - 1;

    // A SoundFont freed since a voice was armed: the voice lets go before anything this block can
    // reach the slot, which may by now hold a different font.
    for (int t = 0; t < SF_VOICE_COUNT; t++) {
        SoundfontVoice& sv = sfVoices[t];
        if (sv.sfSlot >= 0 && sv.sfGen != soundfonts[sv.sfSlot].gen.load()) sv.detach();
    }

    if (stopRampRequested.exchange(false, std::memory_order_acquire)) startStopRamp(blockStartFrame);
    // Before the drain below, so the take's first note already meets the fresh state.
    if (ottRestartRequested.exchange(false, std::memory_order_acquire)) masterChain.ott.restart();
    // ⚠️ Past the stop ramp's end the fading voices are ended: one run off its sample mixes a frame per
    // block and would hold a slot for ~256 blocks, forcing the next take into clicking steals.
    {
        const int64_t rampEnd = stopRampEndFrame.load(std::memory_order_relaxed);
        if (rampEnd >= 0 && blockStartFrame >= rampEnd) {
            stopRampEndFrame.store(-1, std::memory_order_relaxed);
            for (int i = 0; i < MAX_VOICES; i++)
                if (voices[i].isFadingOut) voices[i].stop();
        }
    }
    // A live key's bytes become records here, stamped at this block's first frame, so the drain
    // below takes them. Never during an export: a key is not part of the song.
    if (!b.offlineRender) {
        if (LiveInputSource* live = liveInput.load(std::memory_order_acquire))
            live->drainLiveInput(blockStartFrame, liveClock_);
    }
    paramUpdateQueue.drainUntil(blockEnd, paramBatch);
    killQueue.drainUntil(blockEnd, killBatch);
    noteQueue.drainUntil(blockEnd, noteBatch);
    // ⚠️ After the drain, so an edit made before queuing an event is in force when the event runs;
    // before the dispatch, so a table's EQM or TIM this block lands on top. The instrument data
    // first: the bus EQs are applied from the EQ presets it carries.
    syncInstrumentData();
    applyBusSettings();
    applyFxBusParams();
}

// The drained batches, each record at its exact frame: params, then kills, then notes.
void AudioEngine::dispatchEvents(BlockMix& b) {
    size_t paramIdx = 0, killIdx = 0, noteIdx = 0;

    // ⚠️ One timeline: each queue yields to an earlier record in the ones after it, or a late block
    // (every take's first step) would run a note's params, one frame behind it, before the note.
    // At equal frames: params, kills, notes — a K00 on its own step relies on it.
    const auto dueKill = [&] { return killIdx < killBatch.size() ? killBatch[killIdx].targetFrame : INT64_MAX; };
    const auto dueNote = [&] { return noteIdx < noteBatch.size() ? noteBatch[noteIdx].targetFrame : INT64_MAX; };

    for (int32_t frame = 0; frame < b.numFrames; frame++) {
        int64_t currentFrame = b.startFrame + frame;

        // The scheduler only enqueues: voices are written here, where the mix is the sole writer.
        while (paramIdx < paramBatch.size() && paramBatch[paramIdx].targetFrame <= currentFrame &&
               paramBatch[paramIdx].targetFrame <= std::min(dueKill(), dueNote())) {
            applyParamUpdate(paramBatch[paramIdx++], b);
        }

        while (killIdx < killBatch.size() && killBatch[killIdx].targetFrame <= currentFrame &&
               killBatch[killIdx].targetFrame <= dueNote()) {
            applyKill(killBatch[killIdx++], frame);
        }

        while (noteIdx < noteBatch.size() && noteBatch[noteIdx].targetFrame <= currentFrame) {
            ScheduledNote note = noteBatch[noteIdx++];

            // ⚠️ The instrument is chosen here, not where the note was queued: a sequencer note
            // arrives as a number and becomes a sound on this line.
            if (note.instrumentId >= 0 && !resolveScheduledNote(note)) continue;   // nothing to play

            if (note.isSoundfont) triggerSoundfontNote(note, frame, currentFrame, b.sampleRate);
            else                  triggerSamplerNote(note, frame, currentFrame, b.sampleRate);
        }
    }
}

// One scheduled parameter update, on the voices it names or on the mixer. The fader arms also move
// this block's ramps in `b`.
void AudioEngine::applyParamUpdate(const ScheduledParamUpdate& upd, BlockMix& b) {
    const float sampleRate = b.sampleRate;
    switch (upd.action) {
        case PARAM_UPDATE_PITCH_BEND: {           // PBN on empty step
            if (IAudioVoice* pv = findActiveVoiceForTrack(upd.trackId)) pv->setPitchBendRaw(upd.value);
            break;
        }
        case PARAM_UPDATE_VIBRATO: {              // PVB/PVX on empty step
            if (IAudioVoice* pv = findActiveVoiceForTrack(upd.trackId)) pv->setVibratoRaw(upd.value, upd.value2);
            break;
        }
        case PARAM_UPDATE_WHEEL: {                // a MIDI-in bend: releasing notes bend too, as on a synth
            forEachVoiceOnTrack(upd.trackId, [&](auto& v) { v.midiWheel = upd.value; });
            break;
        }
        case PARAM_UPDATE_TABLE_ROW: {            // THO on empty step
            // ⚠️ All three columns: a THO written in a phrase belongs to none. One inside the table
            // steers the column it is typed in (processTableRow).
            forEachTrackVoice(upd.trackId, [&](auto& v) {
                for (int l = 0; l < TABLE_LANES; ++l) {
                    v.lanes[l].row = (int)upd.value % 16;
                    v.lanes[l].lastProcessed = -1;  // re-apply the row immediately
                }
            });
            break;
        }
        // A per-voice controller. ⚠️ PAN reaches only the note the track is playing; every
        // other one also reaches a SoundFont note still releasing there (forEachTrackVoice).
        case PARAM_UPDATE_VOICE_CC: {
            if (upd.sourceId == songcore::CC_PAN) {
                // Glided, as a table PAN is — a pan that jumps on a sounding note clicks.
                if (IAudioVoice* pv = findActiveVoiceForTrack(upd.trackId)) {
                    if (pv >= static_cast<IAudioVoice*>(&voices[0]) &&
                        pv <= static_cast<IAudioVoice*>(&voices[MAX_VOICES - 1]))
                        voiceGlidePan(*static_cast<Voice*>(pv), upd.value);
                    else
                        voiceGlidePan(*static_cast<SoundfontVoice*>(pv), upd.value);
                }
                break;
            }
            forEachTrackVoice(upd.trackId, [&](auto& v) { applyVoiceCc(v, upd.sourceId, upd.value, sampleRate); });
            break;
        }
        case PARAM_UPDATE_REVERSE: {              // BCK — playback direction (sampler only)
            forEachTrackVoice(upd.trackId, [&](auto& v) { voiceReverse(v, upd.value != 0.0f, upd.value2 != 0.0f); });
            break;
        }
        case PARAM_UPDATE_EQ_SLOT: {              // EQN — per-note EQ preset
            forEachTrackVoice(upd.trackId, [&](auto& v) { applyEqPresetToModule(v.chain.eq, (int)upd.value); });
            break;
        }
        case PARAM_UPDATE_MASTER_EQ: {            // EQM — master/mixer EQ preset (global)
            applyEqPresetToModule(masterChain.masterEq, (int)upd.value);   // audio thread: not the setter
            break;
        }
        // The two morph arms: the targets of the two above, the band values from the ramp. A
        // note-on resets a voice's EQ from the instrument; the next tick re-asserts the morph.
        case PARAM_UPDATE_EQ_BANDS: {             // EQN under AUS/AUF
            forEachTrackVoice(upd.trackId, [&](auto& v) { applyEqBandsToModule(v.chain.eq, upd.eqBands); });
            break;
        }
        case PARAM_UPDATE_CHORD_GLIDE: {          // CHD under AUS/AUF
            forEachTrackVoice(upd.trackId, [&](auto& v) { v.chordGlideTo(upd.chordSemis, upd.value); });
            break;
        }
        case PARAM_UPDATE_SYNTH_PARAMS: {
            if (upd.trackId < 0 || upd.trackId >= SF_VOICE_COUNT) break;
            SynthOverride& o = synthOverride_[upd.trackId];
            if (upd.synthHoldUntil < 0) {          // the transport stopped
                o = SynthOverride{};
            } else if (upd.synthHoldUntil > 0) {   // by hand
                if (o.engine != upd.synthEngine) o = SynthOverride{};
                o.engine = upd.synthEngine;
                o.mask |= upd.synthMask;
                for (int i = 0; i < 16; ++i)
                    if (upd.synthMask >> i & 1) {
                        o.value[i]     = upd.synthValue[i];
                        o.holdUntil[i] = upd.synthHoldUntil;
                    }
            } else {                               // a row of the phrase: all of them, as of that row
                if (upd.synthEngine >= 0) o.engine = upd.synthEngine;
                for (int i = 0; i < 16; ++i) {
                    if (upd.targetFrame < o.holdUntil[i]) continue;
                    const uint16_t bit = static_cast<uint16_t>(1u << i);
                    o.mask = static_cast<uint16_t>((o.mask & ~bit) | (upd.synthMask & bit));
                    o.value[i] = upd.synthValue[i];
                }
            }
            break;
        }
        case PARAM_UPDATE_MASTER_EQ_BANDS: {      // EQM under AUS/AUF (global)
            applyEqBandsToModule(masterChain.masterEq, upd.eqBands);
            break;
        }
        // ⚠️ Both fader arms redo this block's walk, from the block's start toward the new value:
        // the end is what the mix stages ramp to, the member is where the next block carries on
        // from. Write only the target and the glide starts a block late.
        case PARAM_UPDATE_TRACK_VOL: {            // VTR — this track's mixer fader
            if (upd.trackId >= 0 && upd.trackId < 8) {
                const int t = upd.trackId;
                trackVolumes[t].store(upd.value, std::memory_order_relaxed);
                // ⚠️ On a note's own step (it rides one frame behind the note) it does not glide:
                // the new note starts at its level, and what the note cut keeps the old fader
                // while it fades.
                const int64_t sinceOnset = upd.targetFrame - trackOnsetFrame[t];
                if (sinceOnset >= 0 && sinceOnset <= 1) {
                    for (Voice& v : voices)
                        if (v.trackId == t && v.isActive && v.isFadingOut && !v.faderHeld) {
                            v.faderHeld = true;
                            v.faderHeldStart = b.trackVolStart[t];
                            v.faderHeldEnd   = b.trackVolEnd[t];
                        }
                    SoundfontVoice& sv = sfVoices[t];
                    if (sv.isActive && (sv.isReleasingOnly || sv.hasArmedNote) && !sv.faderHeld) {
                        sv.faderHeld = true;
                        sv.faderHeldStart = b.trackVolStart[t];
                        sv.faderHeldEnd   = b.trackVolEnd[t];
                    }
                    b.trackVolStart[t] = b.trackVolEnd[t] = trackVolRamp[t] = upd.value;
                    trackVolSongMove[t] = false;
                } else {
                    b.trackVolEnd[t] = trackVolRamp[t] = glide_toward(b.trackVolStart[t], upd.value, b.faderStep);
                    trackVolSongMove[t] = true;
                }
                if (b.previewBorrows && b.previewTrack == t) {
                    b.trackVolStart[PREVIEW_LANE] = b.trackVolStart[t];
                    b.trackVolEnd[PREVIEW_LANE]   = b.trackVolEnd[t];
                }
            }
            break;
        }
        case PARAM_UPDATE_MASTER_VOL: {           // VMV — the master fader (global)
            masterVolume.store(upd.value, std::memory_order_relaxed);
            b.masterVolEnd = masterVolRamp = glide_toward(b.masterVolStart, upd.value, b.faderStep);
            masterVolSongMove = true;
            break;
        }
        case PARAM_UPDATE_DELAY_TIME: {           // TIM — the delay's echo time (global)
            delaySend.setTimeFree(filterByteOf(upd.value));
            break;
        }
        // An instrument was edited: every voice sounding on it re-reads what a trigger copied.
        // ⚠️ By instrument, not by track — one can be sounding on several at once.
        case PARAM_UPDATE_INSTRUMENT: {
            const int id = upd.instrId;
            if (id < 0 || id >= 256) break;
            const InstrumentParams& ip = instrumentParams[id];
            for (int v = 0; v < MAX_VOICES; v++)
                if (voices[v].isActive && !voices[v].isFadingOut && voices[v].instrId == id) {
                    voiceReloadInstrument(voices[v], ip, sampleRate);
                    // TIMBRE and COLOR ride on the program. The MODEL waits for the next note.
                    if (voices[v].isSynth && voices[v].synthType == songcore::PROGRAM_MACRO &&
                        id < songcore::PROGRAM_SLOTS) {
                        const songcore::Program& p = programs[id].program;
                        voices[v].params.setBase(PARAM_MACRO_TIMBRE, (float)p.macroTimbre);
                        voices[v].params.setBase(PARAM_MACRO_COLOR,  (float)p.macroColor);
                    }
                }
            for (int t = 0; t < SF_VOICE_COUNT; t++)
                if (sfVoices[t].isActive && sfVoices[t].instrId == id)
                    voiceReloadInstrument(sfVoices[t], ip, sampleRate);
            break;
        }
        default: {                                // PARAM_UPDATE_MOD_SOURCE — Vxx phraseVol
            forEachTrackVoice(upd.trackId, [&](auto& v) {
                v.modSourceValues[(ModSourceId)upd.sourceId] = upd.value;
            });
            break;
        }
    }
}

// One scheduled kill, on every voice of its track, at `frame` inside the block.
void AudioEngine::applyKill(const ScheduledKill& kill, int frame) {
    switch (kill.mode) {
        // A live key let go of: unlike an OFF, a one-shot plays out (Voice::keyRelease).
        case KILL_KEY_OFF: forEachVoiceOnTrack(kill.trackId, [&](auto& v) { voiceKeyRelease(v, frame); }); break;
        // An OFF note: each voice type runs its own release, or fades where it has none.
        case KILL_SOFT:    forEachVoiceOnTrack(kill.trackId, [&](auto& v) { v.noteOffAt(frame); });       break;
        case KILL_CUT:     forEachVoiceOnTrack(kill.trackId, [&](auto& v) { voiceCut(v, frame); });        break;
        default:           forEachVoiceOnTrack(kill.trackId, [&](auto& v) { voiceKill(v, frame); });       break;
    }
}

// ⚠️ Each sampler voice runs to the end of the block before the next starts, in pieces cut where
// its table plays a row — so a row starts on its own sample, not on a block edge.
// The edit lock is a try_lock: while a sample is being rewritten the voices advance unmixed — their
// VOL envelopes too, which otherwise step in the mix loop.
void AudioEngine::mixSamplerVoices(BlockMix& b) {
    const int numFrames = b.numFrames;
    std::unique_lock<std::mutex> editLock(sampleEditMutex, std::try_to_lock);
    for (int v = 0; v < MAX_VOICES; v++) {
        Voice& voice = voices[v];
        for (int from = 0; from < numFrames && voice.isActive; ) {
            int to = numFrames;
            if (voice.tableId >= 0) {
                to = from + processTableTick(voice, from, numFrames - from, b.sampleRate);
                if (!voice.isFadingOut) storeTic00Cursor(voice.trackId, voice.tableId, voice.lanes);
            }
            prepareSamplerPiece(voice, to - from, b.sampleRate, editLock.owns_lock());
            if (editLock.owns_lock() && voice.isActive) mixSamplerPiece(voice, b, from, to);
            from = to;
        }
    }
}

// The one place a track's TIC00 cursor is written. ⚠️ Only from the voice that owns the track — a
// sampler voice fading under a new note would make the value depend on slot order.
void AudioEngine::storeTic00Cursor(int trackId, int tableId, const TableLane (&lanes)[TABLE_LANES]) {
    bool anyTic00 = false;
    for (int l = 0; l < TABLE_LANES; ++l) anyTic00 |= (lanes[l].ticRate == 0x00);
    if (!anyTic00 || trackId < 0 || trackId >= SF_VOICE_COUNT) return;
    if (Tic00Cursor* c = tic00Slot(trackId, tableId, /*create=*/true)) {
        for (int l = 0; l < TABLE_LANES; ++l) {
            c->row[l]           = lanes[l].row;
            c->lastProcessed[l] = lanes[l].lastProcessed;
            c->ticRate[l]       = lanes[l].ticRate;
            c->active[l]        = lanes[l].active;
        }
        tic00Sounding[trackId] = tableId;   // what the TABLE screen draws
    }
}

// Where a new note's table columns start. A THO with a note places every column; a TIC00 column goes on
// from the row after the track's last note in this table — read off `live`, the lanes of the voice
// still running it, else off the track's cursor (a voice that ran out); the rest start at the top.
void AudioEngine::tableStartRows(const ScheduledNote& note, const TableLane* live,
                                 const int (&rates)[TABLE_LANES], int (&out)[TABLE_LANES]) {
    int saved[TABLE_LANES] = {-1, -1, -1};
    bool found = false;
    for (int l = 0; live && l < TABLE_LANES; ++l) {
        if (live[l].ticRate != 0x00) continue;
        saved[l] = tic00RowAfter(live[l]);
        found = true;
    }
    if (!found && note.tableId >= 0) {
        if (const Tic00Cursor* c = tic00Slot(note.trackId, note.tableId, /*create=*/false)) {
            for (int l = 0; l < TABLE_LANES; ++l)
                if (c->ticRate[l] == 0x00 && c->active[l]) saved[l] = tic00RowAfter(c->row[l], c->lastProcessed[l]);
        }
    }
    for (int l = 0; l < TABLE_LANES; ++l) {
        if (note.tableStartRow >= 0)                 out[l] = note.tableStartRow % 16;
        else if (rates[l] == 0x00 && saved[l] >= 0)  out[l] = saved[l];
        else                                         out[l] = 0;
    }
}

// A sampler voice's modulation for the next `frames`, then its pan and filter. Each keeps the value
// it had: the mix loop ramps from that to the new one. A `mixed` piece leaves its VOL envelopes to the
// mix loop, which steps them every sample.
void AudioEngine::prepareSamplerPiece(Voice& voice, int frames, float sampleRate, bool mixed) {
    updateVoicePitchMod(voice, frames, sampleRate);

    for (int m = 0; m < 4; m++) voice.voiceMods[m].prevEnvValue = voice.voiceMods[m].envValue;
    updateVoiceModulation(voice, frames, sampleRate, mixed);

    voice.prevPanLeft  = voice.panLeft;
    voice.prevPanRight = voice.panRight;
    if (voiceStepPanGlide(voice, frames)) voice.setPanGains(voice.panGlide.value());
    if (fabsf(voice.params.mod[PARAM_PAN]) > 0.001f)
        voice.setPanGains(fmaxf(0.0f, fminf(1.0f, voice.params.get(PARAM_PAN))));

    voice.chain.filter.snapshotCoeffs();
    if (voice.chain.filter.enabled() &&
            (fabsf(voice.params.mod[PARAM_FILTER_CUT]) > 0.5f ||
             fabsf(voice.params.mod[PARAM_FILTER_RES]) > 0.5f)) {
        int modCut = std::max(0, std::min(255, (int)voice.params.get(PARAM_FILTER_CUT)));
        int modRes = std::max(0, std::min(255, (int)voice.params.get(PARAM_FILTER_RES)));
        voice.chain.filter.setParams(voice.chain.filter.type, modCut, modRes, voice.chain.filter.drive, sampleRate);
    }

    // A sustaining voice ends when its volume envelopes have.
    if (voice.sustains()) {
        bool hasVolMod = false, allDone = true;
        for (const VoiceModSlot& mod : voice.voiceMods) {
            if (mod.dest == ModDest::VOLUME && mod_is_envelope(mod.type)) {
                hasVolMod = true;
                if (!env_done(mod)) allDone = false;
            }
        }
        if (hasVolMod && allDone) voice.isActive = false;
    }
}

// The voice's drive and crush for this piece; returns the downsample. A sample downsamples its read,
// and a change on the sounding note starts the old read's fade — before it, the note just starts
// there; a synth has no read, so the chain's module does it.
static int setSamplerShaping(Voice& voice, bool synth) {
    voice.chain.drive.setDrive(paramWithMod(voice, PARAM_DRIVE, 255));
    const int ds = paramWithMod(voice, PARAM_DOWNSAMPLE, 15);
    voice.chain.crush.setParams(paramWithMod(voice, PARAM_CRUSH, 15), synth ? ds : 0);
    if (!synth && ds != voice.dsLast) {
        if (voice.chain.started) {
            voice.dsPrev = voice.dsLast;
            voice.dsFade.start(1.0f, 0.0f, GLIDE_SAMPLES);
        }
        voice.dsLast = ds;
    }
    return ds;
}

// A mod routed to VOL, across one piece (vol_after_mods): an envelope shapes the level, the rest add to
// it. An envelope is stepped every sample on `env`, a copy of its slot; the rest ramp `from` + `step`.
struct VolMod { float from, step, amount; int slot; VoiceModSlot env; EnvFactors f; };

// The voice's VOL mods in slot order; returns how many.
static int collectVolMods(const Voice& voice, VolMod (&out)[4]) {
    int n = 0;
    for (int m = 0; m < 4; m++) {
        const VoiceModSlot& mod = voice.voiceMods[m];
        if (!mod_running(mod) || mod.dest != ModDest::VOLUME) continue;
        VolMod& v = out[n++];
        v.from   = mod.prevEnvValue;
        v.step   = mod.envValue - mod.prevEnvValue;
        v.amount = mod.effectiveAmt;
        v.slot   = mod_is_envelope(mod.type) ? m : -1;
        if (v.slot >= 0) {
            v.env = mod;
            v.f   = env_factors_for(mod, 1);
        }
    }
    return n;
}

static_assert(synth::FmVoice::NOTES > Voice::CHORD_EXTRA && MacroBank::NOTES > Voice::CHORD_EXTRA,
              "FM and MACRO need one oscillator a chord note");

// One piece of one sampler voice — frames [from, to) of the block — into the output and sends.
void AudioEngine::mixSamplerPiece(Voice& voice, const BlockMix& b, int from, int to) {
    const bool chord = voice.chordExtra > 0;
    if (voice.isSynth) chord ? mixSamplerPieceAs<true, true>(voice, b, from, to)
                             : mixSamplerPieceAs<false, true>(voice, b, from, to);
    else               chord ? mixSamplerPieceAs<true, false>(voice, b, from, to)
                             : mixSamplerPieceAs<false, false>(voice, b, from, to);
}

// A synth voice's sound for frames [from, to) into synthBuf at the same frames: its notes at `rate`
// (1 = C-4) and the chord's ratios, each strummed in, at the chord's input level.
void AudioEngine::renderSynthSource(Voice& voice, int from, int to, float rate, bool chord) {
    const songcore::SynthParams& sp = instrumentParams[voice.instrId].synth;
    const float sr = (float)getSampleRate();
    const int   n  = to - from;
    float* const out = synthBuf + from;
    if (voice.synthType == songcore::PROGRAM_FM) {
        renderFmSource(voice, out, n, rate * synth::C4_HZ, chord, sp, sr);
        return;
    }
    if (voice.synthType == songcore::PROGRAM_MACRO) renderMacroSource(voice, out, n, rate, chord, sr);
    if (songcore::program_va_engine(voice.synthType) >= 0) renderVaSource(voice, out, n, rate, sp);
    if (voice.synthType == songcore::PROGRAM_BOOM) renderDrumSource(voice, out, n, sp);
}

// A BOOM note on voice `v`, after its trigger(): what still rings from the track's last one, then this
// step's drums, each at the step's accent.
void AudioEngine::startDrumVoice(int v, const ScheduledNote& note, const synth::drums::State* carried,
                                 int frame) {
    Voice& voice = voices[v];
    const synth::drums::Bank* bank = drumBankPtr.load(std::memory_order_acquire);
    if (!bank) return;   // renders silence, and ends
    const synth::drums::Patch& patch = instrumentParams[note.sampleId].synth.drum;
    const uint32_t unit = unitCondition(synth::unit::BOOM);
    if (carried) voice.drum = *carried;
    for (int drum = 0; drum < synth::drums::VOICES; ++drum) {
        const synth::unit::Wear w = synth::unit::wear(synth::unit::BOOM, unit, drum);
        voice.drum.speed[drum] = w.semitones == 0.0f ? 1.0f : powf(2.0f, w.semitones / 12.0f);
        voice.drum.loss[drum]  = w.gain;
    }
    if (carried) {
        // The old voice has not mixed this block: it plays up to `frame`, and fades from there.
        voice.drum.skip(*bank, frame, static_cast<double>(bank->rate) / getSampleRate());
        voice.drum.fade_in(KILL_FADE_SAMPLES);
    }
    int mask = note.noteOn.hits;
    if (note.notePitch >= 0 && note.notePitch < synth::drums::VOICES) mask |= 1 << note.notePitch;
    const float gain = synth::drums::accent_gain(patch, note.volume);
    // The closed hat last: it stops the open one.
    for (int drum = 0; drum < synth::drums::VOICES; ++drum)
        if (mask >> drum & 1) voice.drum.trigger(patch, drum, gain);
}

void AudioEngine::renderDrumSource(Voice& voice, float* out, int n, const songcore::SynthParams& sp) {
    const synth::drums::Bank* bank = drumBankPtr.load(std::memory_order_acquire);
    if (!bank) {
        std::fill(out, out + n, 0.0f);
        voice.synthDone = true;
        return;
    }
    voice.drum.render(*bank, sp.drum, out, n, static_cast<double>(bank->rate) / getSampleRate());
    if (voice.drum.finished()) voice.synthDone = true;
}

// The voice a virtual-analog note takes over: the track's last note, of the same instrument and as many
// notes, still sounding. Its engines run on, as the one voice of the hardware: the envelopes start again
// from where they are, and the oscillator and the filter are not cleared. -1: the note starts fresh.
// ⚠️ A VOL modulator starts over with its note, a step on a voice that runs on: such a note starts fresh.
int AudioEngine::vaRunningSlot(const ScheduledNote& note) const {
    const int index = note.isSynth ? songcore::program_va_engine(note.synthType) : -1;
    if (index < 0 || note.sampleId < 0 || note.sampleId >= 256) return -1;
    for (int m = 0; m < 4; m++) {
        const songcore::EngineModSlot& mod = instrumentModSlots[note.sampleId][m];
        if (mod.type != ModType::NONE && mod.dest == ModDest::VOLUME) return -1;
    }
    const int notes = synth::va::engine(index).chords
        ? std::clamp<int>(note.noteOn.chordCount, 1, 1 + Voice::CHORD_EXTRA) : 1;
    for (int v = 0; v < MAX_VOICES; v++) {
        const Voice& old = voices[v];
        if (old.trackId == note.trackId && old.lane == note.noteOn.lane && old.isActive && !old.isFadingOut &&
            old.isSynth && old.va &&
            old.synthType == note.synthType && old.instrId == note.sampleId && old.chordExtra + 1 == notes)
            return v;
    }
    return -1;
}

// The knob as a worn unit reads it: its filter sits a little high or low.
static uint8_t wornParam(const synth::va::Param& p, uint8_t value, const synth::unit::Wear& w) {
    if (w.cutoff == 0 || std::strcmp(p.name, "CUTOFF") != 0) return value;
    const int to = std::clamp(value + w.cutoff * p.top / 255, 0, static_cast<int>(p.top));
    return static_cast<uint8_t>(synth::va::snap(value, to, p.top));
}

// A virtual-analog note on voice `v`, after its trigger(), setChord() and pitch effects: the slot's
// instances of the engine, one a chord note, at the instrument's parameters. One that does not run on
// starts from silence, with what the track's last note of it left.
void AudioEngine::startVaVoice(int v, const ScheduledNote& note, bool sounding) {
    Voice& voice = voices[v];
    const int index = songcore::program_va_engine(note.synthType);
    if (index < 0 || !vaReady[index].load(std::memory_order_acquire)) return;   // renders silence, and ends
    const synth::va::Engine&     e  = synth::va::engine(index);
    const songcore::SynthParams& sp = instrumentParams[note.sampleId].synth;
    const SynthOverride* const o = synthOverride(note.trackId, index);
    const float unit = std::sqrt(std::max(note.volume, 0.0f));
    voice.vaVelocity = std::clamp((int)std::lround(unit * 127.0f), 1, 127);
    for (int i = 0; i < e.paramCount && i < synth::va::PARAMS; ++i) {
        voice.vaParams[i] = sp.vaEngine == index ? sp.va[i] : e.params[i].def;
        if (o && (o->mask >> i & 1)) voice.vaParams[i] = o->value[i];
    }
    // The engines are the first four units.
    static_assert(synth::va::ENGINES == synth::unit::BOOM, "a unit an engine");
    const uint32_t condition = unitCondition(index);
    for (int k = 0; k <= Voice::CHORD_EXTRA; ++k) voice.vaWear[k] = synth::unit::wear(index, condition, k);
    voice.vaSounded = sounding;
    startVaNotes(voice, index);
}

// Each of a virtual-analog voice's notes on its own instance. Again when a table gives the note its
// chord, before it has sounded.
void AudioEngine::startVaNotes(Voice& voice, int index) {
    const int v = (int)(&voice - voices);
    const synth::va::Engine& e = synth::va::engine(index);
    voice.vaNote    = 60.0f + 12.0f * log2f(fmaxf(voice.playbackRate, 1.0e-6f)) + voice.pitchOffset;
    voice.vaPending = 0;
    for (int k = 0; k <= voice.chordExtra; ++k) {
        synth::va::Voice* const va = vaVoices[index][v][k].get();
        (k == 0 ? voice.va : voice.vaChord[k - 1]) = va;
        const bool runs = k < voice.vaRunNotes;
        if (!runs) va->reset();
        for (int i = 0; i < e.paramCount && i < synth::va::PARAMS; ++i)
            va->set(i, wornParam(e.params[i], voice.vaParams[i], voice.vaWear[k]));
        if (!runs && voice.trackId >= 0 && voice.trackId < SF_VOICE_COUNT)
            va->load(vaCarry[index][voice.trackId], voice.vaSounded);
        if (runs) voice.chordWait[k] = voice.vaLead + std::max(voice.chordWait[k], 0);
        // A strum, or the last note's part of the block: not yet.
        if (runs || voice.chordWait[k] > 0) voice.vaPending |= static_cast<uint8_t>(1 << k);
        else va->noteOn(voice.vaTunedNote(k), voice.vaVelocity, false);
    }
}

void AudioEngine::renderVaSource(Voice& voice, float* out, int n, float rate, const songcore::SynthParams& sp) {
    const int index = songcore::program_va_engine(voice.synthType);
    if (!voice.va) {
        std::fill(out, out + n, 0.0f);
        voice.synthDone = true;
        return;
    }
    // An edit reaches the sounding note; an instrument that is no longer this engine's leaves it alone.
    // The phrase's parameter changes go over it.
    const SynthOverride* const o = synthOverride(voice.trackId, index);
    if (sp.vaEngine == index)
        for (int i = 0; i < synth::va::engine(index).paramCount && i < synth::va::PARAMS; ++i) {
            const uint8_t want = o && (o->mask >> i & 1) ? o->value[i] : sp.va[i];
            if (want != voice.vaParams[i]) {
                voice.vaParams[i] = want;
                const synth::va::Param& param = synth::va::engine(index).params[i];
                for (int k = 0; k <= voice.chordExtra; ++k)
                    voice.vaOf(k)->set(i, wornParam(param, want, voice.vaWear[k]));
            }
        }
    voice.vaNote = 60.0f + 12.0f * log2f(fmaxf(rate, 1.0e-6f));
    bool finished = true;
    if (voice.chordExtra == 0 && !voice.vaPending) {
        voice.va->render(out, n, voice.vaTunedNote(0));
        if (const float g = voice.vaWear[0].gain; g != 1.0f)
            for (int i = 0; i < n; i++) out[i] *= g;
        finished = voice.va->finished();
    } else {
        // Each note begins when its strum lets it; the sum is at the chord's input level.
        std::fill(out, out + n, 0.0f);
        for (int k = 0; k <= voice.chordExtra; ++k) {
            synth::va::Voice* const va = voice.vaOf(k);
            int lead = 0;
            if (voice.vaPending >> k & 1) {
                int& wait = voice.chordWait[k];
                const bool runs = k < voice.vaRunNotes;
                lead = std::clamp(wait, 0, n);
                if (runs && lead > 0) {   // the last note, up to this one's turn
                    va->render(synthNoteBuf, lead, voice.vaRunNote[k] + voice.vaWear[k].semitones);
                    for (int i = 0; i < lead; i++) out[i] += synthNoteBuf[i] * voice.vaWear[k].gain;
                }
                if (wait >= n) {   // not its turn in this piece
                    wait -= n;
                    finished = false;
                    continue;
                }
                wait = -DECLICK_SAMPLES;
                voice.vaPending &= static_cast<uint8_t>(~(1 << k));
                if (runs) va->noteOff();   // the gate starts over; the envelope, from where it is
                va->noteOn(voice.vaTunedNote(k), voice.vaVelocity, false);
                if (voice.vaReleased) va->noteOff();   // an OFF came before its turn
            }
            va->render(synthNoteBuf, n - lead, voice.vaTunedNote(k));
            for (int i = lead; i < n; i++) out[i] += synthNoteBuf[i - lead] * voice.vaWear[k].gain;
            finished = va->finished() && finished;
        }
        for (int i = 0; i < n; i++) out[i] *= voice.chordIn;
    }
    // A fading voice is the old note: the track's state is the new one's.
    if (!voice.isFadingOut && voice.trackId >= 0 && voice.trackId < SF_VOICE_COUNT)
        voice.va->save(vaCarry[index][voice.trackId]);
    if (finished) voice.synthDone = true;
}

// FM's notes: each begins when its strum lets it, so its envelopes start with its sound. The voice is
// done when every note's carriers are silent for good.
void AudioEngine::renderFmSource(Voice& voice, float* out, int n, float hz, bool chord,
                                 const songcore::SynthParams& sp, float sr) {
    const int notes = chord ? voice.chordExtra + 1 : 1;
    for (int i = 0; i < n; i++) out[i] = 0.0f;
    for (int k = 0; k < notes; ++k) {
        int& wait = voice.chordWait[k];
        if (wait >= n) {   // not its turn in this piece
            wait -= n;
            continue;
        }
        const int lead = wait > 0 ? wait : 0;
        wait = -DECLICK_SAMPLES;
        const float f = k == 0 ? hz : hz * voice.chordRatioNow(k - 1);
        voice.fm.begin(k, sp.fm, f, sr, sp.fmBright, sp.fmEnv);
        voice.fm.note[k].render(synthNoteBuf, n - lead, f, sr);
        for (int i = lead; i < n; i++) out[i] += synthNoteBuf[i - lead];
    }
    if (chord) for (int i = 0; i < n; i++) out[i] *= voice.chordIn;
    if (voice.fm.finished(notes)) voice.synthDone = true;
}

// A MACRO note on voice `v`, after its trigger(): the oscillators start afresh on the instrument's model,
// at its TIMBRE and COLOR — unless `fresh` is false, when carryMacroVoice keeps them.
void AudioEngine::startMacroVoice(int v, const ScheduledNote& note, bool fresh) {
    Voice& voice = voices[v];
    int model = 0;
    if (note.sampleId >= 0 && note.sampleId < songcore::PROGRAM_SLOTS) {
        const songcore::Program& p = programs[note.sampleId].program;
        model = p.macroModel;
        voice.params.setBase(PARAM_MACRO_TIMBRE, (float)p.macroTimbre);
        voice.params.setBase(PARAM_MACRO_COLOR,  (float)p.macroColor);
    }
    voice.macroModel = model;
    if (!fresh) return;   // carryMacroVoice takes it from where it is
    voice.macroDcIn = voice.macroDcOut = 0.0f;
    macroBank->start(v, model);
}

// MACRO's notes: each oscillator at its note of the chord, strummed in, then a 10 Hz DC blocker standing
// in for the capacitor on the module's output.
void AudioEngine::renderMacroSource(Voice& voice, float* out, int n, float rate, bool chord, float sr) {
    const int   v      = (int)(&voice - voices);
    const float timbre = voice.params.base[PARAM_MACRO_TIMBRE] + voice.modDestValues[PARAM_MACRO_TIMBRE];
    const float color  = voice.params.base[PARAM_MACRO_COLOR]  + voice.modDestValues[PARAM_MACRO_COLOR];
    const float lowest = 60.0f + 12.0f * log2f(fmaxf(rate, 1.0e-6f));
    if (!chord) {
        macroBank->render(v, 0, out, n, lowest, timbre, color, sr);
    } else {
        for (int i = 0; i < n; i++) out[i] = 0.0f;
        for (int k = 0; k <= voice.chordExtra; ++k) {
            const float note = k == 0 ? lowest : lowest + 12.0f * log2f(voice.chordRatioNow(k - 1));
            int&        wait = voice.chordWait[k];
            const int   lead = std::clamp(wait, 0, n);   // unstruck until its turn
            std::fill(synthNoteBuf, synthNoteBuf + lead, 0.0f);
            macroBank->render(v, k, synthNoteBuf + lead, n - lead, note, timbre, color, sr);
            for (int i = 0; i < n; i++) out[i] += synthNoteBuf[i] * strumGain(wait);
        }
        for (int i = 0; i < n; i++) out[i] *= voice.chordIn;
    }
    const float keep = 1.0f - 2.0f * (float)M_PI * 10.0f / sr;
    float dcIn = voice.macroDcIn, dcOut = voice.macroDcOut;
    for (int i = 0; i < n; i++) {
        dcOut  = out[i] - dcIn + keep * dcOut;
        dcIn   = out[i];
        out[i] = dcOut;
    }
    voice.macroDcIn  = dcIn;
    voice.macroDcOut = dcOut;
}

template <bool Chord, bool Synth>
void AudioEngine::mixSamplerPieceAs(Voice& voice, const BlockMix& b, int from, int to) {
    float*    output       = b.output;
    const int numFrames    = b.numFrames;
    const int channelCount = b.channelCount;

    if constexpr (!Synth) {
        if (!voice.sampleData) return;
        // The slot's buffers changed since this voice was triggered: its pointer may be freed.
        if (voice.sampleGen != sampleGen[voice.instrId].load(std::memory_order_relaxed)) {
            voice.stop();
            return;
        }
    }

    const int effDownsample = setSamplerShaping(voice, Synth);
    if constexpr (!Synth) voice.followWindow();

    // ⚠️ After the loop bounds: oscillator mode derives its rate from the loop's length.
    float modulatedRate = getModulatedPlaybackRate(voice);

    // A note dispatched at frame f of the block does not sound before f; an onset beyond this
    // piece waits for the piece that contains it.
    int startFrame = from;
    if (voice.startDelayFrames > 0) {
        if (voice.startDelayFrames >= to) return;
        startFrame = std::max(from, voice.startDelayFrames);
        voice.startDelayFrames = 0;
    }

    if constexpr (Synth) renderSynthSource(voice, startFrame, to, modulatedRate, Chord);

    // ⚠️ The loop below works on locals: its stores into the float buffers may alias any float of
    // the voice, so a field read inside it is reloaded on every sample. What it advances is written
    // back below it — leave it by `break`, never `return`.
    Playhead   ph           = playheadOf(voice, modulatedRate);
    const bool stereo       = ph.right != nullptr;
    const int  lastReadable = voice.sampleLength - 1;   // the read needs idx + 1

    // A chord's other playheads: the voice's own, at their own place and rate. A synth's chord is
    // already in synthBuf.
    constexpr bool Playheads = Chord && !Synth;
    const int chordExtra = Playheads ? voice.chordExtra : 0;
    Playhead  chord[Voice::CHORD_EXTRA];
    bool      chordDone[Voice::CHORD_EXTRA];
    int       chordWait[1 + Voice::CHORD_EXTRA];
    if constexpr (Playheads) chordWait[0] = voice.chordWait[0];
    for (int k = 0; k < chordExtra; ++k) {
        chordWait[k + 1]     = voice.chordWait[k + 1];
        chord[k]             = ph;
        chord[k].position    = voice.chordPos[k];
        chord[k].loopingBack = voice.chordBack[k];
        chord[k].rate        = modulatedRate * voice.chordRatioNow(k);
        chordDone[k]         = voice.chordDone[k];
    }
    const float chordIn = voice.chordIn, chordOut = voice.chordOut;

    // ⚠️ Two ramps, two clocks: the voice's own params ramp across this PIECE (`t`), the mixer's
    // fader and mute gate across the whole BLOCK (`tBlock`) — or a cut piece would step them.
    const int   pieceFrames = to - from;
    const float panLFrom = voice.prevPanLeft,  panLStep = voice.panLeft  - voice.prevPanLeft;
    const float panRFrom = voice.prevPanRight, panRStep = voice.panRight - voice.prevPanRight;
    const float volume   = voice.volume;
    VolMod    volMods[4];
    const int volModCount = collectVolMods(voice, volMods);
    const float volDepth = voice.params.base[PARAM_VOL];
    const float volRouteFrom = voice.prevModDestValues[PARAM_VOL];
    const float volRouteStep = voice.modDestValues[PARAM_VOL] - voice.prevModDestValues[PARAM_VOL];
    const float instrVolFrom = voice.prevModDestValues[PARAM_INSTR_VOL];
    const float instrVolStep = voice.modDestValues[PARAM_INSTR_VOL] - instrVolFrom;
    const float volGlideFrom = voice.volGlideFrom;
    Ramp  volGlide     = voice.volGlide;
    float volRouteLast = voice.volRouteLast;

    // ⚠️ SF_VOICE_COUNT, not 8: the preview lane carries a real fader. Off any track both are 1.
    const int   trackId = voice.trackId;
    const bool  onTrack = trackId >= 0 && trackId < SF_VOICE_COUNT;
    // A driven lane: the loop below leaves fader, mute and sends alone and writes into deskScratch,
    // and the channel does the rest (deskAdd, mixDesk). The loop itself is the same for both.
    const bool  desk      = onTrack && b.desk[trackId] >= 0;
    const bool  direct    = onTrack && !desk;
    if (desk) {
        std::fill(deskScratch + startFrame * 2, deskScratch + to * 2, 0.0f);
        output = deskScratch;
    }
    const float faderFrom = !direct ? 1.0f : voice.faderHeld ? voice.faderHeldStart : b.trackVolStart[trackId];
    const float faderTo   = !direct ? 1.0f : voice.faderHeld ? voice.faderHeldEnd   : b.trackVolEnd[trackId];
    const float faderStep = faderTo - faderFrom;
    const float gateFrom  = direct ? b.gateStart[trackId] : 1.0f;
    const float gateStep  = direct ? b.gateEnd[trackId] - b.gateStart[trackId] : 0.0f;
    const float postFrom  = direct ? b.postStart[trackId] : 0.0f;
    const float postStep  = direct ? b.postEnd[trackId] - b.postStart[trackId] : 0.0f;
    const bool  anyPost   = direct && (b.postStart[trackId] != 0.0f || b.postEnd[trackId] != 0.0f);

    const int dsPrev     = voice.dsPrev;
    Ramp      dsFade     = voice.dsFade;
    Ramp      fadeIn     = voice.fadeIn;

    InstrumentChain& chain = voice.chain;
    const bool chainIdle   = chain.idle();
    bool       chainRan    = false;

    // A fade dispatched at frame f waits for f. Running out of sample starts one below the loop.
    const int fadeStartFrame = voice.fadeStartFrame;
    Ramp      fadeOut        = voice.fadeOut;
    bool      isFadingOut    = voice.isFadingOut;
    bool      isActive       = voice.isActive;
    bool      ranOut         = false;

    const bool   toSends    = !desk && (stemsMode == 0 || stemsMode >= 9);
    Ramp&        revLevel   = voice.reverbSend;
    Ramp&        dlyLevel   = voice.delaySend;
    const bool   toReverb   = toSends && revLevel.audible();
    const bool   toDelay    = toSends && dlyLevel.audible();
    const bool   toOutput   = desk || stemsMode == 0 || trackId == stemsMode - 1;
    float* const revL = revSendBufL; float* const revR = revSendBufR;
    float* const dlyL = dlySendBufL; float* const dlyR = dlySendBufR;
    int       extra[songcore::BUS_EXTRA_COUNT];
    const int extraCount = toSends ? audibleBusSends(voice.busSend, extra) : 0;

    const bool metered = !desk && trackId >= 0 && trackId < 8;
    float peakL = metered ? framePeaksPerTrackL[trackId] : 0.0f;
    float peakR = metered ? framePeaksPerTrackR[trackId] : 0.0f;
    // The OCTA scopes: tracks 0-7 and the preview lane, only while the screen is asking.
    const bool   scoped    = !desk && b.octaWanted && trackId >= 0 && trackId < TRACK_WAVEFORM_COUNT;
    float* const scopeL    = scoped ? trackWaveAccumL[trackId] : nullptr;
    float* const scopeR    = scoped ? trackWaveAccumR[trackId] : nullptr;
    bool         scopeLive = false;
    const bool   monitored = b.monitoredInstrId >= 0 && voice.instrId == b.monitoredInstrId;
    float* const spectrum  = instrSpectrumTempL;

    for (int i = startFrame; i < to; i++) {
        int   idx  = 0;
        float frac = 0.0f;
        if constexpr (!Synth) {
            idx = (int)ph.position;
            // In double, then narrowed: (float)idx is inexact past 2^24 frames.
            frac = (float)(ph.position - (double)idx);

            if (idx < 0) {   // safety hard-stop
                isActive = false;
                break;
            }
            if (idx >= lastReadable) {   // fade rather than stop, so a resonant filter decays
                ph.position = (double)(lastReadable - 1);
                ranOut = true;
                break;
            }
        }

        const float t      = (float)(i - from + 1) / (float)pieceFrames;   // both reach 1 on the last frame
        const float tBlock = (float)(i + 1) / (float)numFrames;
        const float panL   = panLFrom + panLStep * t;
        const float panR   = panRFrom + panRStep * t;
        float volAdd = 0.0f, volShape = 1.0f;
        for (int m = 0; m < volModCount; m++) {
            VolMod& mod = volMods[m];
            if (mod.slot >= 0) {
                stepEnvelope(mod.env, 1, mod.f);
                volShape *= mod.env.envValue * mod.amount;
            } else {
                volAdd += (mod.from + mod.step * t) * mod.amount;
            }
        }
        float volRoute = volRouteFrom + volRouteStep * t;
        if (volGlide.moving()) {   // a table VOL on the sounding note: blend in, never step
            const float k = volGlide.next();
            volRoute = volGlideFrom * k + volRoute * (1.0f - k);
        }
        volRouteLast = volRoute;
        const float volLevel = volModCount ? vol_after_mods(volRoute, volDepth, volAdd, volShape) : volRoute;
        const float gate      = gateFrom + gateStep * tBlock;
        const float trackVol  = (faderFrom + faderStep * tBlock) * gate;
        const float antiClick = Synth ? fadeIn.next() : antiClickGain(fadeIn, ph);

        float procL, procR;
        bool  dsBlend = false;
        float dsOld   = 0.0f;
        if constexpr (Synth) {
            procL = procR = synthBuf[i];
        } else {
            procL = Playhead::read(ph.left, idx, frac, effDownsample);
            procR = stereo ? Playhead::read(ph.right, idx, frac, effDownsample) : procL;
            dsBlend = dsFade.moving();
            if (dsBlend) {   // the downsample changed mid-note: the old read fades out
                dsOld = dsFade.next();
                procL = Playhead::read(ph.left, idx, frac, dsPrev) * dsOld + procL * (1.0f - dsOld);
                if (stereo) procR = Playhead::read(ph.right, idx, frac, dsPrev) * dsOld + procR * (1.0f - dsOld);
            }
        }
        // A strum holds the voice's own playhead where it starts until its turn.
        bool ownWaits = false;
        if constexpr (Playheads) {
            ownWaits = chordWait[0] > 0;
            const float own = strumGain(chordWait[0]);
            procL *= own;
            procR *= own;
            for (int k = 0; k < chordExtra; ++k) {
                if (chordDone[k]) continue;
                const bool waits  = chordWait[k + 1] > 0;
                const float strum = strumGain(chordWait[k + 1]);
                if (waits) continue;
                Playhead& c = chord[k];
                const int cIdx = (int)c.position;
                if (cIdx < 0 || cIdx >= lastReadable) {
                    chordDone[k] = true;
                    continue;
                }
                const float cFrac = (float)(c.position - (double)cIdx);
                float g = strum;   // and a one-shot's own fade into its last frames
                if (c.oneShot) {
                    const float remaining = c.framesLeft();
                    if (remaining >= 0.0f && remaining < (float)DECLICK_SAMPLES) g *= remaining / (float)DECLICK_SAMPLES;
                }
                float cL = Playhead::read(c.left, cIdx, cFrac, effDownsample);
                if (dsBlend) cL = Playhead::read(c.left, cIdx, cFrac, dsPrev) * dsOld + cL * (1.0f - dsOld);
                procL += cL * g;
                if (stereo) {
                    float cR = Playhead::read(c.right, cIdx, cFrac, effDownsample);
                    if (dsBlend) cR = Playhead::read(c.right, cIdx, cFrac, dsPrev) * dsOld + cR * (1.0f - dsOld);
                    procR += cR * g;
                }
                if (!c.advance()) chordDone[k] = true;
            }
            procL *= chordIn;
            procR *= chordIn;
        }
        chainRan = true;
        if (!chainIdle) {
            chain.filter.setInterpolatedCoeffs(t);
            if (stereo) {   // on copies: a local whose address is taken stays in memory all loop
                float l = procL, r = procR;
                chain.processStereo(l, r);
                procL = l;
                procR = r;
            } else {
                procL = chain.processMono(procL);
            }
        }
        if (!stereo) procR = procL;   // a mono sample feeds both lanes

        // Sends are tapped below the velocity and the VOL mods, ABOVE the instrument's VOL and, on a
        // PRE track, the fader — but below the mute, so a muted track stops feeding the reverb and delay.
        float scalar = volume * volLevel;
        if constexpr (Chord) scalar *= chordOut;
        procL *= scalar;
        procR *= scalar;

        // ⚠️ The voice's own fades (anti-click, KIL/steal) must reach the sends too, or a send
        // gets a waveform cut mid-cycle and rings the click on in its tail.
        const bool fading    = isFadingOut && i >= fadeStartFrame;
        float      voiceFade = antiClick;
        float      fo        = 1.0f;
        if (fading) {
            fo = fadeOut.next();
            voiceFade *= fo;
            if (!fadeOut.moving()) {
                isFadingOut = false;
                isActive    = false;
            }
        }

        const float sendGate = anyPost ? gate * sendFader(faderFrom + faderStep * tBlock, postFrom + postStep * tBlock)
                                       : gate;
        if (toReverb || toDelay) {
            if (toReverb) {
                const float rev = revLevel.next() * sendGate;
                revL[i] += procL * voiceFade * panL * rev;
                revR[i] += procR * voiceFade * panR * rev;
            }
            if (toDelay) {
                const float dly = dlyLevel.next() * sendGate;
                dlyL[i] += procL * voiceFade * panL * dly;
                dlyR[i] += procR * voiceFade * panR * dly;
            }
        }
        for (int e = 0; e < extraCount; e++) {
            FxBus& bus = *blockBus_[extra[e]];
            const float level = voice.busSend[extra[e]].next() * sendGate;
            bus.inL[i] += procL * voiceFade * panL * level;
            bus.inR[i] += procR * voiceFade * panR * level;
        }

        const float instrVol  = instrVolFrom + instrVolStep * t;
        const float dryGain   = volModCount ? instr_vol_factor(volRoute, volDepth, volAdd, instrVol) : instrVol;
        const float globalMul = trackVol * antiClick * dryGain;
        procL *= globalMul;
        procR *= globalMul;
        if (fading) {   // not an unconditional × fo: the multiplies cost more than the test
            procL *= fo;
            procR *= fo;
        }
        const float sampleL = procL * panL;
        const float sampleR = procR * panR;

        if (toOutput) {
            output[i * channelCount] += sampleL;
            output[i * channelCount + 1] += sampleR;
        }

        if (metered && !isFadingOut) {
            peakL = peak_hold(peakL, sampleL);
            peakR = peak_hold(peakR, sampleR);
        }
        if (scoped || monitored) {
            if (scoped) {
                if (!isFadingOut) scopeLive = true;
                scopeL[i] += sampleL;
                scopeR[i] += sampleR;
            }
            if (monitored) spectrum[i] += 0.5f * (sampleL + sampleR);
        }

        if (!isActive) break;
        if constexpr (!Synth) {
            if (ownWaits) continue;
            if (!ph.advance()) {
                ranOut = true;
                break;
            }
        }
    }

    voice.position         = ph.position;
    voice.loopingBack      = ph.loopingBack;
    if constexpr (Playheads) voice.chordWait[0] = chordWait[0];
    for (int k = 0; k < chordExtra; ++k) {
        voice.chordWait[k + 1] = chordWait[k + 1];
        voice.chordPos[k]  = chord[k].position;
        voice.chordBack[k] = chord[k].loopingBack;
        voice.chordDone[k] = chordDone[k];
    }
    for (int m = 0; m < volModCount; m++)
        if (volMods[m].slot >= 0) voice.voiceMods[volMods[m].slot] = volMods[m].env;
    voice.volGlide         = volGlide;
    voice.volRouteLast     = volRouteLast;
    voice.dsFade           = dsFade;
    voice.fadeIn           = fadeIn;
    voice.fadeOut          = fadeOut;
    voice.isFadingOut      = isFadingOut;
    voice.isActive         = isActive;
    if constexpr (Synth) ranOut = ranOut || voice.synthDone;
    if (ranOut) voice.startFadeOut();   // no-op if already fading
    if (chainIdle && chainRan) chain.touch();
    if (desk) deskAdd(voice, trackId, deskScratch, startFrame, to, b);
    if (metered) {
        framePeaksPerTrackL[trackId] = peakL;
        framePeaksPerTrackR[trackId] = peakR;
    }
    if (scopeLive) trackWasActive[trackId] = true;
}

// Each SoundFont voice is rendered in pieces cut where its table plays a row, as the sampler voices
// are: TSF takes pitch and pan per render call, so a row's transpose starts on its own frame. The
// chain runs per piece; the gate, the sends and the output once across the block.
void AudioEngine::mixSoundfontVoices(BlockMix& b) {
    const int numFrames = b.numFrames;
    for (int t = 0; t < SF_VOICE_COUNT; t++) {
        SoundfontVoice& sv = sfVoices[t];
        if (!sv.isActive) continue;

        const int slot = sv.sfSlot;
        // Valid until this block ends.
        tsf* h = (slot >= 0 && slot < MAX_SOUNDFONTS) ? soundfonts[slot].handle.load() : nullptr;
        if (h) {
            memset(sfBuf,    0, sizeof(float) * numFrames * 2);
            memset(sfDryBuf, 0, sizeof(float) * numFrames * 2);
        }
        for (int from = 0; from < numFrames; ) {
            int to = numFrames;
            if (sv.tableId >= 0) {
                to = from + processTableTick(sv, from, numFrames - from, b.sampleRate);
                storeTic00Cursor(t, sv.tableId, sv.lanes);
            }
            prepareSoundfontPiece(sv, t, from, to - from, b.sampleRate);
            if (h) renderSoundfontPiece(sv, t, h, b, from, to);
            from = to;
        }
        sv.strumBlockEnd(numFrames);
        if (!h) continue;

        bool stopFadeDone = false;
        const float trackPeak = mixTrackBuffer(sv, t, sfBuf, sfDryBuf, b, stopFadeDone);

        // A released note is rendered until TSF goes silent — unless an ADSR VOL release is
        // still running: that one ends the note itself (prepareSoundfontPiece).
        if (sv.isReleasingOnly && trackPeak < 0.0005f) {
            bool adsrReleasing = false;
            for (const VoiceModSlot& mod : sv.voiceMods)
                if (mod.dest == ModDest::VOLUME && env_releasing(mod)) adsrReleasing = true;
            if (!adsrReleasing) sv.hardStop();
        }

        // The stop ramp reached zero inside this block; its last samples are already in the bus.
        if (stopFadeDone) sv.hardStop();
    }
}

// A SoundFont voice's modulation for the next `frames` of the block, from frame `from`: the note's
// gain, pan, filter, drive, crush and the pitch wheel, each held across the piece.
void AudioEngine::prepareSoundfontPiece(SoundfontVoice& sv, int t, int from, int frames, float sampleRate) {
    updateVoiceModulation(sv, frames, (float)sampleRate);

    // The note's gain at the end of this piece, and — for a note armed this block — at its
    // onset, where an envelope with an attack starts from zero. A finished AHD/ADSR still
    // counts: its value is 0, and skipping it would bring the note back at full volume.
    float noteVol   = sv.modDestValues[PARAM_VOL];
    float onsetVol  = noteVol;
    bool  hasVolMod = false, hasVolEnv = false, volEnvDone = true;
    float volAdd = 0.0f, volShape = 1.0f, onsetShape = 1.0f;
    for (int m = 0; m < 4; m++) {
        VoiceModSlot& mod = sv.voiceMods[m];
        if (!mod_running(mod) || mod.dest != ModDest::VOLUME) continue;
        hasVolMod = true;
        if (mod_is_envelope(mod.type)) {
            hasVolEnv = true;
            if (!env_done(mod)) volEnvDone = false;
            volShape   *= mod.envValue * mod.effectiveAmt;
            onsetShape *= (mod.attackSamples > 0 ? 0.0f : 1.0f) * mod.effectiveAmt;
        } else {
            volAdd += mod.envValue * mod.effectiveAmt;
        }
    }
    if (hasVolMod) {
        const float depth = sv.params.base[PARAM_VOL];
        noteVol  = vol_after_mods(noteVol, depth, volAdd, volShape);
        onsetVol = vol_after_mods(onsetVol, depth, volAdd, onsetShape);
    }
    sv.volGainFrom = sv.hasArmedNote ? onsetVol : sv.volGain;
    sv.volGainTo   = noteVol;
    const float instrVol = sv.modDestValues[PARAM_INSTR_VOL];
    const float dryGain  = hasVolMod ? instr_vol_factor(sv.modDestValues[PARAM_VOL], sv.params.base[PARAM_VOL],
                                                        volAdd, instrVol)
                                     : instrVol;
    sv.instrGainFrom = sv.hasArmedNote ? dryGain : sv.instrGain;
    sv.instrGainTo   = dryGain;
    // A table VOL on the sounding note blends in, as the sampler's does, a piece at a time. The
    // table tick keeps the pieces short meanwhile, so the steps are small ramps.
    if (sv.volGlide.moving() && !sv.hasArmedNote) {
        const float k = sv.volGlide.skip(frames);
        sv.volGainTo  = sv.volGlideFrom * k + noteVol * (1.0f - k);
    }
    // TSF pans on its own channel. Only when modulated or gliding, so an unmodulated voice keeps
    // the pan the note or a PAN effect gave it.
    const bool panModded = fabsf(sv.params.mod[PARAM_PAN]) > 0.001f;
    const float modPan = panModded ? fmaxf(0.0f, fminf(1.0f, sv.params.get(PARAM_PAN))) : 0.0f;

    int volSlot = sv.sfSlot;
    const bool panGliding = voiceStepPanGlide(sv, frames);
    if ((panModded || panGliding) && volSlot >= 0 && volSlot < MAX_SOUNDFONTS) {
        tsf* h = soundfonts[volSlot].handle.load();
        if (h) tsf_channel_set_pan(h, t, panModded ? modPan : sv.panGlide.value());
    }

    // Every VOL envelope has finished: the note ends, faded from where this piece's ramp leaves
    // it, so a partial AMT cannot end in a step. (An armed note's envelopes have only just started.)
    if (hasVolEnv && volEnvDone && !sv.hasArmedNote) sv.startStopFade(DECLICK_SAMPLES, from);

    sv.chain.filter.snapshotCoeffs();
    if (sv.chain.filter.enabled() &&
            (paramWithMod(sv, PARAM_FILTER_CUT, 255) != (int)sv.params.base[PARAM_FILTER_CUT] ||
             paramWithMod(sv, PARAM_FILTER_RES, 255) != (int)sv.params.base[PARAM_FILTER_RES])) {
        filterFromBus(sv, sv.chain.filter.type, sampleRate);
    }
    // The SF chain does its own downsampling: there is no read address here to quantize.
    sv.chain.drive.setDrive(paramWithMod(sv, PARAM_DRIVE, 255));
    sv.chain.crush.setParams(paramWithMod(sv, PARAM_CRUSH, 15), paramWithMod(sv, PARAM_DOWNSAMPLE, 15));

    sv.applyPitchMod((float)sampleRate, frames);
}

// Channel t's frames [from, to) into `buf` at the same frames, each strummed key sounded on its own
// frame: TSF starts a key at a render call's first frame.
void AudioEngine::renderSoundfontKeys(SoundfontVoice& sv, tsf* h, int t, float* buf, int from, int to) {
    while (from < to) {
        int next = to;
        for (int k = 0; k < sv.strumCount; ++k) next = std::min(next, std::max(from, sv.strumAt[k]));
        if (next == from) {
            sv.fireStrumKeys(h, from);
            continue;
        }
        tsf_render_float_channel(h, t, buf + from * 2, next - from, 0 /* overwrite */);
        from = next;
    }
}

// One piece of one SoundFont voice — frames [from, to) of the block — rendered into sfBuf at the
// same frames, with the note's gain, the track fader and the voice's chain on it.
void AudioEngine::renderSoundfontPiece(SoundfontVoice& sv, int t, tsf* h, const BlockMix& b, int from, int to) {
    const int numFrames = b.numFrames;
    // The note starts at its own frame; what is before it belongs to what the track was playing.
    // An armed note's onset always lies in the voice's first piece: its table's clocks start there.
    int sfStart = from;
    if (sv.startDelayFrames > 0) {
        sfStart = std::max(from, std::min(sv.startDelayFrames, to));
        sv.startDelayFrames = 0;
    }
    // The note sounding here keeps the fader it had when a VTR on the next note's step moved it.
    // On a driven lane the fader and PRE / POST are the channel's: mixDesk.
    const bool  desk       = b.desk[t] >= 0;
    const float faderStart = desk ? 1.0f : sv.faderHeld ? sv.faderHeldStart : b.trackVolStart[t];
    const float faderEnd   = desk ? 1.0f : sv.faderHeld ? sv.faderHeldEnd   : b.trackVolEnd[t];
    const float newStart = desk ? 1.0f : b.trackVolStart[t], newEnd = desk ? 1.0f : b.trackVolEnd[t];
    const float postStart = desk ? 0.0f : b.postStart[t], postEnd = desk ? 0.0f : b.postEnd[t];
    if (!sv.hasArmedNote) {
        // A note-off dispatched mid-block is sent between two renders, so TSF's release begins on
        // its frame: TSF steps its envelope from a render call's first frame.
        const int offAt = sv.pendingTsfOffAt;
        if (offAt > from && offAt < to) {
            renderSoundfontKeys(sv, h, t, sfBuf, from, offAt);
            sv.keysOff(h, sv.pendingTsfOffNote);
            renderSoundfontKeys(sv, h, t, sfBuf, offAt, to);
            sv.pendingTsfOffAt = -1;
        } else {
            // Due at or before this piece — or carried over at 0 from a block that did not
            // render this voice.
            if (offAt >= 0 && offAt <= from) {
                sv.keysOff(h, sv.pendingTsfOffNote);
                sv.pendingTsfOffAt = -1;
            }
            renderSoundfontKeys(sv, h, t, sfBuf, from, to);
        }
        applyGainRamp(sfBuf + from * 2, to - from, sv.volGainFrom, sv.volGainTo);
        runChain(sv.chain, sfBuf, from, to);
        addDry(sfBuf, sfDryBuf, from, to, sv.instrGainFrom, sv.instrGainTo, faderStart, faderEnd, numFrames);
        fadeSend(sfBuf, from, to, faderStart, faderEnd, postStart, postEnd, numFrames);
    } else {
        // ⚠️ A steal renders the two notes apart, each through its own chain, VOL and fader, and adds them:
        // the old one up to `fadeEnd` (past the new onset) through `cutChain`, faded at its output — TSF's
        // own release steps per 64 — and only then cut; the new one from its onset. `fadeEnd` is clamped
        // to the piece.
        const int fadeEnd   = std::min(to, sfStart + DECLICK_SAMPLES);
        const int rampStart = std::max(from, fadeEnd - DECLICK_SAMPLES);
        const int rampLen   = fadeEnd - rampStart;
        tsf_render_float_channel(h, t, sfBuf + from * 2, fadeEnd - from, 0 /* overwrite */);
        // The old note keeps the gain it ended the last piece on — the new note's envelope has
        // already replaced the mods, and must not reach the note it cuts.
        applyGainRamp(sfBuf + from * 2, fadeEnd - from, sv.volGain, sv.volGain);
        if (sv.cutting) runChain(sv.cutChain, sfBuf, from, fadeEnd);
        Ramp out;
        out.start(1.0f, 0.0f, rampLen - 1);   // at zero on the last frame
        for (int i = rampStart; i < fadeEnd; i++) {
            const float g = out.next();
            sfBuf[i * 2]     *= g;
            sfBuf[i * 2 + 1] *= g;
        }
        addDry(sfBuf, sfDryBuf, from, fadeEnd, sv.instrGain, sv.instrGain, faderStart, faderEnd, numFrames);
        fadeSend(sfBuf, from, fadeEnd, faderStart, faderEnd, postStart, postEnd, numFrames);
        sv.cutting   = false;
        sv.faderHeld = false;
        // Now the old voices can be cut: the samples they contributed are already at zero.
        sv.fireArmedNote(h, sfStart);
        // sfNoteBuf at the same frames as sfBuf, so the fader's ramp lines up.
        const int noteFrames = to - sfStart;
        if (noteFrames > 0) {
            float* const note = sfNoteBuf;
            renderSoundfontKeys(sv, h, t, note, sfStart, to);
            applyGainRamp(note + sfStart * 2, noteFrames, sv.volGainFrom, sv.volGainTo);
            runChain(sv.chain, note, sfStart, to);
            addDry(note, sfDryBuf, sfStart, to, sv.instrGainFrom, sv.instrGainTo, newStart, newEnd, numFrames);
            fadeSend(note, sfStart, to, newStart, newEnd, postStart, postEnd, numFrames);
            for (int i = sfStart * 2; i < to * 2; i++) sfBuf[i] += note[i];
        }
    }
    sv.volGain   = sv.volGainTo;
    sv.instrGain = sv.instrGainTo;
}

// The intra-block frames above were for THIS block. A voice the block did not mix (the sample
// edit lock was held, the handle was gone) keeps its fade or note-off and takes it from the
// next block's first frame — one block late, never one block early.
void AudioEngine::carryFadesToNextBlock() {
    for (int v = 0; v < MAX_VOICES; v++) voices[v].fadeStartFrame = 0;
    for (int t = 0; t < SF_VOICE_COUNT; t++) {
        sfVoices[t].stopFadeStartFrame = 0;
        if (sfVoices[t].pendingTsfOffAt > 0) sfVoices[t].pendingTsfOffAt = 0;
    }
}

// The OCTA scopes, only while OCTA is shown. try_lock: the UI holds this mutex while it copies the
// scopes, and one block missing from a scope is invisible.
void AudioEngine::captureTrackScopes(const BlockMix& b) {
    if (!b.octaWanted) return;
    std::unique_lock<std::mutex> lock(waveformMutex, std::try_to_lock);
    if (!lock.owns_lock()) return;
    for (int t = 0; t < TRACK_WAVEFORM_COUNT; t++) trackHasVoice[t] = trackWasActive[t];
    for (int i = 0; i < b.numFrames; i++) {
        for (int t = 0; t < TRACK_WAVEFORM_COUNT; t++) {
            // × masterVolEnd: the accumulators are filled pre-master, and OCTA shows what leaves it.
            trackWaveformBuffer[t][trackWaveformIndex] =
                (trackWaveAccumL[t][i] + trackWaveAccumR[t][i]) * 0.5f * b.masterVolEnd;
        }
        trackWaveformIndex = (trackWaveformIndex + 1) % WAVEFORM_SIZE;
    }
}

// The dry sum's gate, then the send buses and their returns onto the output.
void AudioEngine::mixBuses(const BlockMix& b) {
    float* const output    = b.output;
    const int numFrames    = b.numFrames;
    const int channelCount = b.channelCount;
    // Each level here ramps across the block from where the last one ended (walkMixerRamps).
    const auto at = [numFrames](float start, float end, int i) {
        return start + (end - start) * ((float)(i + 1) / (float)numFrames);
    };

    // ⚠️ Every voice's audio meets here, ahead of everything that keeps state across blocks: the
    // delay and reverb lines, the master EQ, OTT/DUST and the limiter. A non-finite sample past this
    // point would stay in them until the app restarts.
    copy_finite(output, output, numFrames * channelCount);
    copy_finite(revSendBufL, revSendBufL, numFrames); copy_finite(revSendBufR, revSendBufR, numFrames);
    copy_finite(dlySendBufL, dlySendBufL, numFrames); copy_finite(dlySendBufR, dlySendBufR, numFrames);

    // ⚠️ The dry gate, for soloing a send return: every send has already tapped above this
    // multiply, where eight track mutes would also silence what feeds the reverb.
    if (b.dryGateStart < 1.0f || b.dryGateEnd < 1.0f) {
        for (int i = 0; i < numFrames; i++) {
            const float g = at(b.dryGateStart, b.dryGateEnd, i);
            output[i * channelCount]     *= g;
            output[i * channelCount + 1] *= g;
        }
    }

    processBuses(b);
    // Only while the spectrum UI is polling; try_lock, and a block that finds it held is dropped.
    if (b.spectrumWanted) {
        std::unique_lock<std::mutex> lock(spectrumMutex, std::try_to_lock);
        if (lock.owns_lock()) {
            for (int i = 0; i < numFrames; i++) {
                delaySpectrumBuffer[delaySpectrumWriteIdx] = 0.5f * (dlyWetL[i] + dlyWetR[i]);
                delaySpectrumWriteIdx = (delaySpectrumWriteIdx + 1) % SPECTRUM_SIZE;
                reverbSpectrumBuffer[reverbSpectrumWriteIdx] = 0.5f * (revWetL[i] + revWetR[i]);
                reverbSpectrumWriteIdx = (reverbSpectrumWriteIdx + 1) % SPECTRUM_SIZE;
            }
        }
    }
    for (int i = 0; i < numFrames; i++) {
        // ⚠️ A return's mute rides below its module, so a muted reverb keeps building its tail.
        const float rvReturn = at(b.revReturnStart, b.revReturnEnd, i);
        const float dlReturn = at(b.dlyReturnStart, b.dlyReturnEnd, i);
        const float rvGate   = at(b.revGateStart, b.revGateEnd, i);
        const float dlGate   = at(b.dlyGateStart, b.dlyGateEnd, i);
        float rv  = revWetL[i] * rvReturn * rvGate;
        float rvR = revWetR[i] * rvReturn * rvGate;
        float dl  = dlyWetL[i] * dlReturn * dlGate;
        float dlR = dlyWetR[i] * dlReturn * dlGate;
        if (stemsMode == 0) {
            output[i * channelCount]     += rv + dl;
            output[i * channelCount + 1] += rvR + dlR;
        } else if (stemsMode == 9) {
            output[i * channelCount]     += rv;
            output[i * channelCount + 1] += rvR;
        } else if (stemsMode == 10) {
            output[i * channelCount]     += dl;
            output[i * channelCount + 1] += dlR;
        }
        // modes 1-8: no send returns (dry track stems)
        frameSendPeakRevL = peak_hold(frameSendPeakRevL, rv);
        frameSendPeakRevR = peak_hold(frameSendPeakRevR, rvR);
        frameSendPeakDelL = peak_hold(frameSendPeakDelL, dl);
        frameSendPeakDelR = peak_hold(frameSendPeakDelR, dlR);
    }
    mixFxReturns(b);
}

// The master fader, the master chain, and the monitored instrument's spectrum.
void AudioEngine::mixMaster(const BlockMix& b) {
    float* const output    = b.output;
    const int numFrames    = b.numFrames;
    const int channelCount = b.channelCount;

    // MIX is one more channel strip: DRIVE, FILTER and PAN take the sum, above its fader. Its EQ is the
    // master chain's, below the fader: all linear, so the order does not change the sound. A stem is not
    // the mix.
    const bool mixPan = b.panCutStart[STRIP_MIX][0] != 0.0f || b.panCutEnd[STRIP_MIX][0] != 0.0f ||
                        b.panCutStart[STRIP_MIX][1] != 0.0f || b.panCutEnd[STRIP_MIX][1] != 0.0f;
    const bool mixFilter = stripFilterKnob_[STRIP_MIX].load(std::memory_order_relaxed) != 0 ||
                           stripFilter_[STRIP_MIX].enabled() || stripFilter_[STRIP_MIX].typeFade.moving();
    const bool mixBox = blockInsert_[insertMix()] != nullptr;
    if (stemsMode == 0 && (deskMaster.active() || mixBox || mixFilter || mixPan)) {
        float left[PROCESS_SUBBLOCK], right[PROCESS_SUBBLOCK];
        for (int i = 0; i < numFrames; i++) {
            left[i]  = output[i * channelCount];
            right[i] = output[i * channelCount + 1];
        }
        deskMaster.process(left, right, numFrames);
        runInsert(insertMix(), left, right, numFrames);
        stripFilter(STRIP_MIX, left, right, numFrames, b.sampleRate);
        for (int i = 0; mixPan && i < numFrames; i++) {
            const float at = (float)(i + 1) / (float)numFrames;
            const float* from = b.panCutStart[STRIP_MIX];
            const float* to   = b.panCutEnd[STRIP_MIX];
            left[i]  *= 1.0f - (from[0] + (to[0] - from[0]) * at);
            right[i] *= 1.0f - (from[1] + (to[1] - from[1]) * at);
        }
        for (int i = 0; i < numFrames; i++) {
            output[i * channelCount]     = left[i];
            output[i * channelCount + 1] = right[i];
        }
    } else {
        deskMaster.process(nullptr, nullptr, 0);   // off: its next turn glides
        stripFilter_[STRIP_MIX].fresh = false;
    }

    // The master fader over dry and returns alike, before the limiter. The meters were filled
    // pre-master and are scaled by the block's end value.
    if (b.masterVolStart != 1.0f || b.masterVolEnd != 1.0f) {
        applyGainRamp(output, numFrames, b.masterVolStart, b.masterVolEnd);
        for (int t = 0; t < 8; t++) {
            framePeaksPerTrackL[t] *= b.masterVolEnd;
            framePeaksPerTrackR[t] *= b.masterVolEnd;
        }
        frameSendPeakRevL *= b.masterVolEnd;
        frameSendPeakRevR *= b.masterVolEnd;
        frameSendPeakDelL *= b.masterVolEnd;
        frameSendPeakDelR *= b.masterVolEnd;
        for (int k = 0; k < songcore::BUS_EXTRA_COUNT; k++) {
            frameFxPeakL_[k] *= b.masterVolEnd;
            frameFxPeakR_[k] *= b.masterVolEnd;
        }
    }

    // Master EQ → bus FX → limiter; a stems render takes the limiter only.
    masterChain.limit = masterLimiter_.load(std::memory_order_relaxed) || masterChain.limiter.preGain > 1.0f;
    if (stemsMode == 0)
        masterChain.process(output, numFrames, channelCount);
    else if (masterChain.limit)
        masterChain.limiter.process(output, numFrames, channelCount);

    // Only when an instrument is being monitored (EQ screen), and never block on the UI read.
    if (b.monitoredInstrId >= 0) {
        std::unique_lock<std::mutex> lock(spectrumMutex, std::try_to_lock);
        if (lock.owns_lock()) {
            for (int i = 0; i < numFrames; i++) {
                // × masterVolEnd: filled pre-master, drawn post-master.
                instrSpectrumBuffer[instrSpectrumWriteIdx] = instrSpectrumTempL[i] * b.masterVolEnd;
                instrSpectrumWriteIdx = (instrSpectrumWriteIdx + 1) % SPECTRUM_SIZE;
            }
        }
    }
}

void AudioEngine::processLiveBlock(float* output, int numFrames, int channelCount, float sampleRate) {
    const auto blockStart = std::chrono::steady_clock::now();

    setFlushToZeroForCurrentThread();

    std::fill_n(output, numFrames * channelCount, 0.0f);

    // During offline WAV render: output silence and let renderOffline process the queue. The keys
    // pressed meanwhile are dropped, not saved up — see setLiveInput.
    if (isOfflineRendering.load()) {
        metroClickPos_ = -1;   // a click in flight does not come back after the export
        if (LiveInputSource* live = liveInput.load(std::memory_order_acquire)) live->discardLiveInput();
        return;
    }

    // One anchor for the whole callback, on the device's line: its sub-blocks run faster than real time.
    const int64_t startUs = std::chrono::duration_cast<std::chrono::microseconds>(
                                blockStart.time_since_epoch()).count();
    deviceClock_.on_callback(globalFrameCounter.load(std::memory_order_relaxed), startUs, numFrames,
                             static_cast<int>(sampleRate));
    liveClock_.us         = startUs;
    liveClock_.frame      = getDeviceFrame(startUs);
    liveClock_.sampleRate = static_cast<int>(sampleRate);

    const int64_t firstFrame = globalFrameCounter.load(std::memory_order_relaxed);

    // ⚠️ Chunked at PROCESS_SUBBLOCK, as renderOffline is: a device period resolves notes too coarsely.
    int processed = 0;
    while (processed < numFrames) {
        int chunk = std::min((int)numFrames - processed, PROCESS_SUBBLOCK);
        processAudioBlock(output + processed * channelCount, chunk, channelCount, sampleRate);
        processed += chunk;
    }

    masterTap_.push(output, numFrames, channelCount);

    // ⚠️ After the tape, so a take holds no click, and after the master chain: a click through the
    // limiter would duck the whole mix on every beat.
    renderMetronome(output, numFrames, channelCount, sampleRate, firstFrame);

    // The master scope and the meters below take their mutex with try_lock, as the spectrum does:
    // the audio thread never waits for the UI, and one block missing from either is invisible.
    {
        std::unique_lock<std::mutex> lock(waveformMutex, std::try_to_lock);
        if (lock.owns_lock()) {
            for (int i = 0; i < numFrames; i++) {
                waveformDownsampleCounter++;
                if (waveformDownsampleCounter >= WAVEFORM_DOWNSAMPLE) {
                    waveformBuffer[waveformIndex] = output[i * channelCount];
                    waveformIndex = (waveformIndex + 1) % WAVEFORM_SIZE;
                    waveformDownsampleCounter = 0;
                }
            }
        }
    }

    // The master spectrum, only while a screen is polling it.
    if ((nowMs() - lastSpectrumReadMs.load(std::memory_order_relaxed)) < CAPTURE_IDLE_MS) {
        std::unique_lock<std::mutex> lock(spectrumMutex, std::try_to_lock);
        if (lock.owns_lock()) {
            for (int i = 0; i < numFrames; i++) {
                spectrumBuffer[spectrumWriteIdx] = channelCount > 1
                    ? 0.5f * (output[i * channelCount] + output[i * channelCount + 1])
                    : output[i * channelCount];
                spectrumWriteIdx = (spectrumWriteIdx + 1) % SPECTRUM_SIZE;
            }
        }
    }

    // The mixer's meters: each decays, then takes this block's peak if that is higher.
    {
        std::unique_lock<std::mutex> lock(peakMutex, std::try_to_lock);
        if (lock.owns_lock()) {
            const auto meter = [](float& held, float blockPeak) { held = fmaxf(held * PEAK_DECAY, blockPeak); };
            for (int t = 0; t < 8; t++) {
                meter(trackPeaksL[t], framePeaksPerTrackL[t]);
                meter(trackPeaksR[t], framePeaksPerTrackR[t]);
            }
            float maxL = 0.0f, maxR = 0.0f;
            for (int i = 0; i < numFrames; i++) {
                maxL = peak_hold(maxL, output[i * channelCount]);
                maxR = peak_hold(maxR, output[i * channelCount + 1]);
            }
            meter(masterPeakL, maxL);
            meter(masterPeakR, maxR);
            meter(sendPeakRevL, frameSendPeakRevL);
            meter(sendPeakRevR, frameSendPeakRevR);
            meter(sendPeakDelL, frameSendPeakDelL);
            meter(sendPeakDelR, frameSendPeakDelR);
            for (int k = 0; k < songcore::BUS_EXTRA_COUNT; k++) {
                meter(fxPeakL_[k], frameFxPeakL_[k]);
                meter(fxPeakR_[k], frameFxPeakR_[k]);
            }
        }
    }

    int sounding = 0;
    for (int v = 0; v < MAX_VOICES; v++) sounding += voices[v].isActive;
    for (int t = 0; t < SF_VOICE_COUNT; t++) sounding += sfVoices[t].isActive;
    activeVoices_.store(sounding, std::memory_order_relaxed);

    recordBlockTiming(blockStart, numFrames, sampleRate);
}

void AudioEngine::recordBlockTiming(std::chrono::steady_clock::time_point start, int numFrames,
                                    float sampleRate) {
    if (numFrames <= 0 || sampleRate <= 0.0f) return;
    const int64_t ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                           std::chrono::steady_clock::now() - start).count();
    // A load is busy time over sound time, in tenths of a percent.
    const auto load = [sampleRate](int64_t busyNs, int64_t frames) {
        return (int)std::min<double>(busyNs * (double)sampleRate / (frames * 1e6), 1e6);
    };
    const int blockLoad = load(ns, numFrames);
    timingBusyNs += ns;
    timingFrames += numFrames;
    timingWorst   = std::max(timingWorst, blockLoad);
    loadBins_[std::min(blockLoad, LOAD_BINS - 1)].fetch_add(1, std::memory_order_relaxed);
    int worst = loadWorst_.load(std::memory_order_relaxed);
    while (blockLoad > worst && !loadWorst_.compare_exchange_weak(worst, blockLoad, std::memory_order_relaxed)) {}
    if (blockLoad >= 1000) timingLateBlocks.fetch_add(1, std::memory_order_relaxed);
    if (timingFrames < (int64_t)sampleRate) return;

    timingPubFrames.store(numFrames, std::memory_order_relaxed);
    timingPubRate.store((int)sampleRate, std::memory_order_relaxed);
    timingPubMean.store(load(timingBusyNs, timingFrames), std::memory_order_relaxed);
    timingPubWorst.store(timingWorst, std::memory_order_relaxed);
    timingBusyNs = 0;
    timingFrames = 0;
    timingWorst  = 0;
}

void AudioEngine::takeLoads(uint32_t* bins, int& worst) {
    for (int i = 0; i < LOAD_BINS; i++) bins[i] = loadBins_[i].exchange(0, std::memory_order_relaxed);
    worst = loadWorst_.exchange(0, std::memory_order_relaxed);
}

AudioEngine::BlockTiming AudioEngine::getBlockTiming() const {
    BlockTiming t;
    t.blockFrames = timingPubFrames.load(std::memory_order_relaxed);
    t.sampleRate  = timingPubRate.load(std::memory_order_relaxed);
    t.meanLoad    = timingPubMean.load(std::memory_order_relaxed);
    t.worstLoad   = timingPubWorst.load(std::memory_order_relaxed);
    t.lateBlocks  = timingLateBlocks.load(std::memory_order_relaxed);
    return t;
}
