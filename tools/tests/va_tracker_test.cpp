// va_tracker_test — a virtual-analog instrument in the tracker: it saves and loads (.ptp and .pti), and
// the song's render makes sound.
#include "common.h"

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

    std::puts("va tracker ok");
    return 0;
}
