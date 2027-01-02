// TABLETOP's side of PageInput (ui/page.h): what the shared dispatcher files ask of it.

#include "ui/dispatch/dispatch_common.h"

#include "tabletop/manual.h"

namespace pt::ui {

GestureResult InputDispatcher::TabletopInput::handle(Gesture g) { return owner.tabletopController_.tabletop_layer(g); }
bool InputDispatcher::TabletopInput::above() const { return owner.tabletopController_.tabletop_away(); }
void InputDispatcher::TabletopInput::come_back() { owner.tabletopController_.tabletop_return(); }

void InputDispatcher::boot_tabletop() {
    s_.currentScreen = ScreenType::PROJECT;
    s_.tabletop.away = true;
    tabletopOwed_    = true;
    open_tabletop_if_owed();
}

void InputDispatcher::open_tabletop_if_owed() {
    if (!tabletopOwed_ || (s_.confirm.is_open() && s_.confirm.kind == ConfirmDialogState::Kind::RECOVER)) return;
    tabletopOwed_ = false;
    tabletopController_.open_tabletop();
}

void InputDispatcher::TabletopInput::help_manual() {
    if (owner.s_.tabletop.open) owner.s_.tabletop.manual = static_cast<int>(tabletop::page_of(owner.s_.tabletop));
}

void InputDispatcher::TabletopInput::mute_targets(int (&out)[8], int& count) const {
    const tabletop::State& t = owner.s_.tabletop;
    // A device on the table: all of its tracks.
    const bool onPlace = t.screen == tabletop::Screen::TABLE;
    if (onPlace && tabletop::table_item(t.rig, t.cell) == tabletop::Item::DEVICE) {
        const tabletop::Device& d = t.rig.device[t.cell];
        for (int i = 0; i < d.trackCount; ++i) out[count++] = d.tracks[i];
    // A sequencer on the table: the tracks its cables reach.
    } else if (onPlace && tabletop::table_item(t.rig, t.cell) == tabletop::Item::SEQ) {
        const tabletop::Seq& seq = t.rig.seq[static_cast<int>(tabletop::table_seq(t.rig, t.cell))];
        unsigned mask = 0;
        for (const int device : seq.part)
            for (int i = 0; device >= 0 && i < t.rig.device[device].trackCount; ++i)
                mask |= 1u << t.rig.device[device].tracks[i];
        for (int track = 0; track < 8; ++track)
            if (mask >> track & 1) out[count++] = track;
    // A channel of LIVE 4: its group.
    } else if (t.desk() && tabletop::strip_bus(t.strip) >= 0) {   // a return: MIXER's own channel
        out[count++] = songcore::MIX_CH_REVERB + tabletop::strip_bus(t.strip);
    } else if (t.desk() && t.live() && !tabletop::on_returns_page(t.strip) && t.channel < tabletop::CHANNELS) {
        const unsigned mask = tabletop::channel_tracks(owner.host_.project(), t.rig, t.channel);
        for (int track = 0; track < 8; ++track)
            if (mask >> track & 1) out[count++] = track;
    } else if (owner.tabletopController_.tabletop_track() >= 0) {
        out[count++] = owner.tabletopController_.tabletop_track();
        // A drum group's second sounds: the tracks the machine took for them go with it.
        const int device = t.desk() ? -1 : owner.tabletopController_.tabletop_focus();
        if (device >= 0 && tabletop::is_drum(t.rig.device[device].kind)) {
            const tabletop::Device& d     = t.rig.device[device];
            const int               pad   = t.view[device].pad;
            const int               voice = d.kind == tabletop::DeviceKind::CRATE ? pad : tabletop::PAD_VOICE[pad];
            for (int i = tabletop::home_tracks(d); i < d.trackCount && count < 8; ++i)
                if (tabletop::holds_group(owner.host_.project(), d, d.tracks[i], voice)) out[count++] = d.tracks[i];
        }
    }
}

void InputDispatcher::TabletopInput::confirmed(ConfirmDialogState::Kind kind) {
    tabletop::State& t = owner.s_.tabletop;
    switch (kind) {
        case ConfirmDialogState::Kind::RESET_SOUND:  owner.tabletopController_.tabletop_reset(); break;
        case ConfirmDialogState::Kind::WIPE_PATTERN: owner.tabletopController_.tabletop_wipe(); break;
        case ConfirmDialogState::Kind::ARP_OVERWRITE:   // ORBIT's WRITE, else MINIKEY's
            if (t.seq == static_cast<int>(tabletop::SeqKind::ORBIT))
                owner.tabletopController_.tabletop_orbit_write(t.seqView[t.seq].key, t.ringAsked, /*confirmed=*/true);
            else
                owner.tabletopController_.tabletop_arp_write(/*confirmed=*/true);
            break;
        default: break;
    }
}

}  // namespace pt::ui
