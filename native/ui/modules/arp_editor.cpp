#include "ui/modules/arp_editor.h"

#include <algorithm>
#include <iterator>

#include "ui/helpers.h"

namespace pt::ui {

using songcore::ArpModel;
using songcore::ArpResult;
using songcore::ArpSettings;

namespace {

constexpr int WIDTH     = 510;
constexpr int HEIGHT    = 392;
constexpr int LABEL_X   = 10;
constexpr int NOTE_X    = 100;
constexpr int NOTE_STEP = 4 * CHAR_W;
constexpr int VALUE_X   = 170;
constexpr int STEP_X    = 390;                  // the preview column: step, note, mark
constexpr int STEP_NOTE_X = STEP_X + 2 * CHAR_W;
constexpr int STEP_MARK_X = 480;
static_assert(NOTE_X + (ARP_NOTE_COLUMNS - 1) * NOTE_STEP + 3 * CHAR_W <= STEP_X,
              "the chord cells run into the preview");

constexpr int START_LIMIT = 999;

int wrap(int v, int n) { return ((v % n) + n) % n; }
std::string signed_text(int v) { return (v >= 0 ? "+" : "") + std::to_string(v); }
// "=6T": exactly six tics. "NEAR 4T": the setting is not a whole number of tics and was rounded.
std::string tics_text(int tics, bool exact) { return (exact ? " =" : " NEAR ") + std::to_string(tics) + "T"; }

template <int N>
int step_rate(const int (&order)[N], int rate, int direction) {
    int at = 0;
    for (int i = 0; i < N; ++i)
        if (order[i] == rate) at = i;
    return order[wrap(at + direction, N)];
}

const char* row_label(ArpRow row, ArpModel model) {
    const bool jd = model == ArpModel::JD08;
    switch (row) {
        case ArpRow::NOTES1:
        case ArpRow::NOTES2:      return "NOTE";
        case ArpRow::VEL1:
        case ArpRow::VEL2:        return "VOL";
        case ArpRow::INSTRUMENT:  return "INST";
        case ArpRow::TYPE:        return jd ? "MODE" : "TYPE";
        case ArpRow::RHYTHM:      return "RHYTHM";
        case ArpRow::SHUFFLE:     return jd ? "SHUFFLE" : "SWING";
        case ArpRow::SHUFFLE_RES: return "SHUF RES";
        case ArpRow::OCTAVE:      return jd ? "OCT" : "OCTAVES";
        case ArpRow::TRANSPOSE:   return "TRANSPOSE";
        case ArpRow::GATE:        return jd ? "DURATION" : "GATE";
        case ArpRow::RATE:        return jd ? "RATE" : "SYNC RATE";
        case ArpRow::VELOCITY:    return jd ? "VELOCITY" : "VEL MODE";
        case ArpRow::CHANCE:      return "CHANCE";
        case ArpRow::SEED:        return "SEED";
        case ArpRow::START:       return "START";
        case ArpRow::WRITE:
        case ArpRow::COUNT:       break;
    }
    return "";
}

std::string row_value(ArpRow row, const ArpSettings& s, ArpModel model, const ArpResult& r) {
    const bool jd = model == ArpModel::JD08;
    switch (row) {
        case ArpRow::INSTRUMENT: return songcore::hex2(s.instrument);
        case ArpRow::TYPE:       return jd ? songcore::ARP_JD_MODES[s.jdMode] : songcore::ARP_SM_TYPES[s.smType];
        case ArpRow::RHYTHM:     return std::to_string(s.smRhythm);
        case ArpRow::SHUFFLE:
            return (jd ? signed_text(s.jdShuffle) + "%" : std::to_string(s.smSwing)) +
                   tics_text(r.shiftTics, r.shiftExact);
        case ArpRow::SHUFFLE_RES: return s.jdShuffle8th ? "8TH" : "16TH";
        case ArpRow::OCTAVE:      return jd ? signed_text(s.jdOct) : std::to_string(s.smOctaves);
        case ArpRow::TRANSPOSE:   return signed_text(s.jdTranspose);
        case ArpRow::GATE: {
            const std::string v = jd ? std::to_string(s.jdDuration) + "%" : std::to_string(s.smGate);
            return r.notes.empty() ? v : v + tics_text(r.gateTics, r.gateExact);
        }
        case ArpRow::RATE:     return songcore::ARP_RATES[jd ? s.jdRate : s.smRate].name;
        case ArpRow::VELOCITY:
            if (jd) return s.jdVelocity ? songcore::hex2(s.jdVelocity) : "REAL";
            return s.smPlayed ? "PLAYED" : "RHYTHM";
        case ArpRow::CHANCE:
            if (s.smType == songcore::ARP_SM_CHORD2) return "100% ONLY";
            return std::to_string(s.smChance) + "%";
        case ArpRow::SEED:  return songcore::hex2(s.seed);
        case ArpRow::START: return signed_text(s.start);
        case ArpRow::WRITE: return "WRITE";
        default:            return "";
    }
}

}  // namespace

void arp_edit(ArpSettings& s, ArpModel model, ArpRow row, int column, int direction, bool big,
              int phraseNotes, int before) {
    const bool jd = model == ArpModel::JD08;
    const auto step = [&](int& v, int small, int large, int lo, int hi) {
        v = std::clamp(v + direction * (big ? large : small), lo, hi);
    };
    switch (row) {
        case ArpRow::NOTES1:
        case ArpRow::NOTES2: {
            int& n = s.notes[static_cast<size_t>(arp_note_index(row, column))];
            if (n >= 0) step(n, 1, 12, 12, 127);
            break;
        }
        case ArpRow::VEL1:
        case ArpRow::VEL2: {
            const size_t i = static_cast<size_t>(arp_note_index(row, column));
            if (s.notes[i] >= 0) step(s.velocities[i], 1, 16, 0, 127);
            break;
        }
        case ArpRow::INSTRUMENT: step(s.instrument, 1, 16, 0, songcore::POOL_INSTRUMENTS - 1); break;
        case ArpRow::TYPE:
            if (jd) s.jdMode = wrap(s.jdMode + direction, static_cast<int>(std::size(songcore::ARP_JD_MODES)));
            else    s.smType = wrap(s.smType + direction, static_cast<int>(std::size(songcore::ARP_SM_TYPES)));
            break;
        case ArpRow::RHYTHM:
            s.smRhythm = 1 + wrap(s.smRhythm - 1 + direction * (big ? 8 : 1), songcore::ARP_RHYTHM_COUNT);
            break;
        case ArpRow::SHUFFLE:
            if (jd) step(s.jdShuffle, 1, 10, -100, 100);
            else    step(s.smSwing, 1, 10, 20, 80);
            break;
        case ArpRow::SHUFFLE_RES: s.jdShuffle8th = 1 - s.jdShuffle8th; break;
        case ArpRow::OCTAVE:
            if (jd) step(s.jdOct, 1, 1, -3, 3);
            else    step(s.smOctaves, 1, 1, 1, 6);
            break;
        case ArpRow::TRANSPOSE: step(s.jdTranspose, 1, 12, -36, 36); break;
        case ArpRow::GATE:
            if (jd) step(s.jdDuration, 1, 10, 0, 100);
            else    step(s.smGate, 1, 16, 0, 127);
            break;
        case ArpRow::RATE:
            if (jd) s.jdRate = step_rate(songcore::ARP_JD_RATES, s.jdRate, direction);
            else    s.smRate = step_rate(songcore::ARP_SUMMIT_RATES, s.smRate, direction);
            break;
        case ArpRow::VELOCITY:
            if (jd) step(s.jdVelocity, 1, 16, 0, 127);
            else    s.smPlayed = 1 - s.smPlayed;
            break;
        case ArpRow::CHANCE:
            if (s.smType != songcore::ARP_SM_CHORD2) step(s.smChance, 1, 10, 0, 100);
            break;
        case ArpRow::SEED: s.seed = wrap(s.seed + direction * (big ? 16 : 1), 256); break;
        case ArpRow::START: {
            const int by = big ? (direction > 0 ? phraseNotes : before) : 1;
            s.start      = std::clamp(s.start + direction * by, -START_LIMIT, START_LIMIT);
            break;
        }
        case ArpRow::WRITE:
        case ArpRow::COUNT: break;
    }
}

void arp_reset(ArpSettings& s, ArpModel model, ArpRow row, int column) {
    const bool        jd = model == ArpModel::JD08;
    const ArpSettings d;
    switch (row) {
        case ArpRow::NOTES1:
        case ArpRow::NOTES2: {
            const size_t i  = static_cast<size_t>(arp_note_index(row, column));
            s.notes[i]      = -1;
            s.velocities[i] = 0x7F;
            break;
        }
        case ArpRow::VEL1:
        case ArpRow::VEL2: s.velocities[static_cast<size_t>(arp_note_index(row, column))] = 0x7F; break;
        case ArpRow::INSTRUMENT:  s.instrument = d.instrument; break;
        case ArpRow::TYPE:        if (jd) s.jdMode = d.jdMode; else s.smType = d.smType; break;
        case ArpRow::RHYTHM:      s.smRhythm = d.smRhythm; break;
        case ArpRow::SHUFFLE:     if (jd) s.jdShuffle = d.jdShuffle; else s.smSwing = d.smSwing; break;
        case ArpRow::SHUFFLE_RES: s.jdShuffle8th = d.jdShuffle8th; break;
        case ArpRow::OCTAVE:      if (jd) s.jdOct = d.jdOct; else s.smOctaves = d.smOctaves; break;
        case ArpRow::TRANSPOSE:   s.jdTranspose = d.jdTranspose; break;
        case ArpRow::GATE:        if (jd) s.jdDuration = d.jdDuration; else s.smGate = d.smGate; break;
        case ArpRow::RATE:        if (jd) s.jdRate = d.jdRate; else s.smRate = d.smRate; break;
        case ArpRow::VELOCITY:    if (jd) s.jdVelocity = d.jdVelocity; else s.smPlayed = d.smPlayed; break;
        case ArpRow::CHANCE:      s.smChance = d.smChance; break;
        case ArpRow::SEED:        s.seed = d.seed; break;
        case ArpRow::START:       s.start = d.start; break;
        case ArpRow::WRITE:
        case ArpRow::COUNT:       break;
    }
}

void arp_insert_note(ArpSettings& s, int index) {
    int note = 60;   // C-4
    for (int i = 0; i < index; ++i)
        if (s.notes[static_cast<size_t>(i)] >= 0) note = s.notes[static_cast<size_t>(i)];
    s.notes[static_cast<size_t>(index)]      = note;
    s.velocities[static_cast<size_t>(index)] = 0x7F;
}

void draw_arp_editor(Canvas& c, int x, int y, const ArpEditorState& e, const ArpSettings& s,
                     ArpModel model, int phraseId, const Theme& t) {
    const ArpResult r = songcore::arp_generate(model, s);
    c.fill_rect(x, y, WIDTH, HEIGHT, t.background);

    const int headerY = y + TEXT_PADDING;
    c.label(model == ArpModel::JD08 ? "ARP JD-08" : "ARP SUMMIT", x + LABEL_X, headerY, t.textTitle);
    c.text(c.cased("PHRASE ") + songcore::hex2(phraseId), x + VALUE_X + 2 * CHAR_W, headerY, t.textParam);

    int textY = headerY + ROW_HEIGHT;
    for (int i = 0; i < static_cast<int>(ArpRow::COUNT); ++i) {
        const ArpRow row = static_cast<ArpRow>(i);
        if (!arp_row_visible(row, model)) continue;
        const bool onRow = e.row == row;
        draw_cell_label(c, row_label(row, model), x + LABEL_X, textY, onRow, t);

        if (arp_row_has_columns(row)) {
            const bool vol = row == ArpRow::VEL1 || row == ArpRow::VEL2;
            for (int column = 0; column < ARP_NOTE_COLUMNS; ++column) {
                const size_t n     = static_cast<size_t>(arp_note_index(row, column));
                const bool   empty = s.notes[n] < 0;
                const std::string text =
                    empty ? (vol ? "--" : "---")
                          : vol ? songcore::hex2(s.velocities[n])
                                : songcore::note_name(songcore::note_from_midi(s.notes[n]));
                draw_cell(c, text, x + NOTE_X + column * NOTE_STEP, textY, onRow && e.column == column,
                          /*is_selected=*/false, empty, t.textValue, t);
            }
        } else {
            const std::string value = c.cased(row_value(row, s, model, r));
            const int valueX = x + (row == ArpRow::WRITE ? LABEL_X : VALUE_X);
            draw_cursor_cell(c, value, valueX, textY, onRow, t.textValue, t);
        }

        // Beside WRITE: why it cannot, or what it will do that the settings do not say.
        if (row == ArpRow::WRITE) {
            std::string message;
            if (r.error) message = r.error;
            else if (r.restHeld) message = "FIRST REST NOT SILENT";
            else if (r.oldVolume) message = "1ST NOTE: LAST VOL";
            else if (e.noChords && songcore::arp_chord_type(model, s)) message = "INST PLAYS NO CHORDS";
            else if (r.addedNote >= 0)
                message = "CHD ADDS " + songcore::note_name(songcore::note_from_midi(r.addedNote));
            c.text(c.cased(message), x + LABEL_X + 7 * CHAR_W, textY,
                   r.error ? t.textPlayhead : t.textParam);
        }
        textY += ROW_HEIGHT;
    }

    // ── What the phrase would hold ───────────────────────────────────────────────────────────────
    for (int step = 0; step < songcore::PHRASE_ROWS; ++step) {
        const int rowY = headerY + step * ROW_HEIGHT;
        const songcore::ArpNote* first = nullptr;
        int count = 0;
        if (!r.error)
            for (const songcore::ArpNote& n : r.notes)
                if (n.tic / songcore::TICS_PER_STEP == step) {
                    if (!first) first = &n;
                    ++count;
                }
        const bool off = !r.error && songcore::note_is_off(r.steps[static_cast<size_t>(step)].note);
        c.text(songcore::hex2(step).substr(1), x + STEP_X, rowY, step % 4 == 0 ? t.textParam : t.textEmpty);
        const std::string name = first ? songcore::note_name(songcore::note_from_midi(first->midi))
                                       : off ? "OFF" : "---";
        c.text(name, x + STEP_NOTE_X, rowY, first || off ? t.textValue : t.textEmpty);
        if (count > 1) c.text("+", x + STEP_MARK_X, rowY, t.textValue);
        else if (first && first->chord >= 0) c.text("C", x + STEP_MARK_X, rowY, t.textValue);
    }
}

}  // namespace pt::ui
