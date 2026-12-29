// va_tracker_test — a virtual-analog instrument in the tracker: it saves and loads (.ptp and .pti), and
// the song's render makes sound.
#include "common.h"

#include <cstdint>
#include <cstring>

using namespace songcore;

int main() {
    const synth::va::Engine& acid = synth::va::acid_engine();
    CHECK(acid.paramCount > 0 && acid.presetCount > 1);

    Project p = make_default_project();
    Instrument& ins = p.instruments[0];
    ins.instrumentType = InstrumentType::ACID;
    va_apply_preset(ins, acid, 2);
    va_set(ins, acid, 1, 0x7B);
    p.tracks[0].chainRefs = {0};
    p.chains[0].phraseRefs[0] = 0;
    p.phrases[0].steps[0].note = Note{0, 3};
    p.phrases[0].steps[4].note = Note{7, 3};
    p.phrases[0].steps[4].volume = 0x40;   // under the accent velocity

    // .ptp
    Rig rig;
    rig.load(p);
    const Instrument& back = rig.host.project().instruments[0];
    CHECK(back.instrumentType == InstrumentType::ACID);
    CHECK(back.va == ins.va);
    CHECK(va_preset(back, acid) == 2);
    CHECK(va_value(back, acid, 1) == 0x7B);

    // .pti
    InstrumentPreset preset;
    preset.instrument = ins;
    const InstrumentPreset loaded = parse_instrument_preset(nlohmann::json::parse(serialize_instrument_preset(preset)));
    CHECK(loaded.instrument.instrumentType == InstrumentType::ACID);
    CHECK(loaded.instrument.va == ins.va);

    // The render: sound, and another preset is another sound.
    const std::string first = rig.render(p);
    CHECK(audible(first));
    va_apply_preset(ins, acid, 5);
    Rig other;
    const std::string second = other.render(p);
    CHECK(audible(second));
    CHECK(first != second);

    // A note entered on ACID is not accented, so DECAY changes it. On any other instrument V stays.
    PhraseStep step;
    Instrument sampler;
    new_note_volume(sampler, step);
    CHECK(step.volume == 0x7F);
    new_note_volume(ins, step);
    CHECK(step.volume == 0x60);
    for (PhraseStep& s : p.phrases[0].steps) s.volume = step.volume;
    va_set(ins, acid, 4, 0x00);
    Rig shortDecay;
    const std::string dry = shortDecay.render(p);
    va_set(ins, acid, 4, 0xFF);
    Rig longDecay;
    CHECK(longDecay.render(p) != dry);

    // The engine hands the charge on: the second note differs with the accent of the first, long after
    // the first note's fade.
    Project two = make_default_project();
    two.instruments[0].instrumentType = InstrumentType::ACID;
    two.tracks[0].chainRefs = {0};
    two.chains[0].phraseRefs[0] = 0;
    two.phrases[0].steps[0].note = Note{0, 3};
    two.phrases[0].steps[1].note = Note{0, 3};
    const auto second_note = [&two](int firstVolume) {
        two.phrases[0].steps[0].volume = firstVolume;
        Rig r;
        const std::string wav = r.render(two);
        // From 20 ms into row 1, 50 ms of it. The WAV's byte rate is at offset 28.
        uint32_t byteRate = 0;
        std::memcpy(&byteRate, wav.data() + 28, sizeof byteRate);
        const size_t rowBytes = 15.0 / two.tempo * byteRate;
        const size_t from = 44 + ((rowBytes + byteRate / 50) & ~size_t{7});
        CHECK(wav.size() > from + byteRate / 20);
        return wav.substr(from, byteRate / 20);
    };
    CHECK(second_note(0x7F) != second_note(0x60));

    // A retrigger restarts MONO's envelope in GATE trigger mode, where a second key press does not.
    const synth::va::Engine& mono = synth::va::mono_engine();
    const auto held = [&mono](bool retrigger) {
        const auto va = mono.make();
        va->prepare(48000.0f);
        va->set(15, 0x01);   // SW: GATE trigger
        va->noteOn(48.0f, 100, false);
        std::vector<float> out(24000);
        va->render(out.data(), 24000, 48.0f);
        const auto voice = std::make_unique<::Voice>();
        voice->isActive   = true;
        voice->isSynth    = true;
        voice->va         = va.get();
        voice->vaNote     = 48.0f;
        voice->vaVelocity = 100;
        if (retrigger) voice->retrigger(0);
        va->render(out.data(), 24000, 48.0f);
        return out;
    };
    CHECK(held(false) == held(false));
    CHECK(held(true) != held(false));

    // An edit skips the values that would change nothing.
    Instrument synthIns;
    synthIns.instrumentType = InstrumentType::HOOVER;
    const synth::va::Engine& hoover = synth::va::hoover_engine();
    va_set(synthIns, hoover, 0, 0x45);
    va_set(synthIns, hoover, 0, 0x46);
    CHECK(va_value(synthIns, hoover, 0) == 0x50);

    std::puts("va tracker ok");
    return 0;
}
