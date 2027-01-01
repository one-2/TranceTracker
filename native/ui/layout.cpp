#include "ui/layout.h"

#include "ui/navigation.h"
#include "ui/rack_view.h"

#include "ui/guide.h"

#include <algorithm>
#include <string>

#include "songcore/project_ops.h"
#include "songcore/scales.h"
#include "songcore/timing.h"
#include "tabletop/draw.h"
#include "ui/buttons.h"
#include "ui/clipboard.h"
#include "ui/fx_columns.h"
#include "ui/helpers.h"
#include "ui/modules/fx_helper_overlay.h"
#include "ui/modules/folder_picker_overlay.h"
#include "ui/modules/instrument_picker_overlay.h"
#include "ui/modules/map_picker_overlay.h"
#include "ui/modules/render_dialog.h"
#include "ui/overlays.h"
#include "ui/song_pointer.h"
#include "ui/tabletop_map.h"
#include "ui/ui_fonts.h"

namespace pt::ui {

namespace {

constexpr int STATUS_MAX_CHARS = 34;   // one line
}  // namespace

// Where the status line and the tape's clock go, on the scope strip.
static constexpr int STRIP_MID   = SCREEN_SPACER + OscilloscopeModule::HEIGHT / 2;
static constexpr int STRIP_ROW_1 = STRIP_MID - 18;
static constexpr int STRIP_ROW_2 = STRIP_MID + 4;

static std::string tape_words(const Canvas& c, int seconds) {
    const int s = seconds % 60;
    return c.cased("TAPE ") + std::to_string(seconds / 60) + (s < 10 ? ":0" : ":") + std::to_string(s);
}

void TrackerLayout::draw(Canvas& c, const AppState& s) {
    c.set_font(ui_font_named(s.settings.fontName));
    c.set_case(static_cast<TextCase>(clamp(s.settings.textCase, 0, 2)));
    draw_frame(c, s);
    if (s.project) draw_button_locks(c, s);

    if (s.settings.loadView && s.project) draw_load_view(c, s);

    // These two are outside `draw_frame`, which the full-screen modules return from early.
    if (s.helpFull && s.project) helpOverlay_.draw(c, help_topic(s), s.theme, s.tabletop.open);
    draw_loading_strip(c, s.loading, s.theme);
}

void TrackerLayout::draw_frame(Canvas& c, const AppState& s) {
    c.fill_rect(0, 0, DESIGN_W, DESIGN_H, s.theme.background);

    if (!s.project) return;

    if (full_screen_module(s)) {
        draw_full_screen(c, s);
        // Over its title rows, only while a button is held.
        if (guide_held(s)) helpPanel_.draw(c, SIDE_SPACER, SCREEN_SPACER, guide_lines(c, s), s.theme);
    } else {
        // The visualizer draws even under TABLETOP: its spectrum bars decay a step each frame.
        draw_scope_strip(c, s);

        // TABLETOP paints over the editor's place, so what it hides is not drawn (half of its frame time).
        if (!s.tabletop.open || overlay_in_editor(s)) draw_editor(c, s);

        if (s.currentScreen != ScreenType::SETTINGS) draw_right_bar(c, s);

        // Over the visualizer. The guide carries both in its own lines.
        if (!guide_up(s)) {
            draw_status_line(c, s);
            draw_selection_clipboard(c, s);
            if (s.tapeOn) c.text(tape_words(c, s.tapeSeconds), SIDE_SPACER + 10, STRIP_ROW_2, 0xFFFF0000);
        }
    }
    draw_overlays(c, s);
}

// ─── LOAD VIEW ───────────────────────────────────────────────────────────────────────────────────
// Over the top of whatever is there, inside the screen. It gives way to a held button's help and to a
// status message.
void TrackerLayout::draw_load_view(Canvas& c, const AppState& s) {
    if (s.helpFull || guide_held(s) || !s.statusMessage.empty() || s.loadViewLines[0].empty()) return;
    c.fill_rect(SIDE_SPACER, SCREEN_SPACER, HelpPanelModule::WIDTH, 2 * ROW_HEIGHT + TEXT_PADDING,
                s.theme.vizBackground);
    for (int i = 0; i < 2; ++i)
        c.text(s.loadViewLines[i], SIDE_SPACER + TEXT_PADDING, SCREEN_SPACER + TEXT_PADDING + i * ROW_HEIGHT,
               s.theme.textValue);
}

// ─── The file browser, sample editor and rack: full screen, no furniture ─────────────────────────
void TrackerLayout::draw_full_screen(Canvas& c, const AppState& s) {
    const Theme& t = s.theme;
    if (s.currentScreen == ScreenType::FILE_BROWSER) {
        fileBrowser_.draw(c, 0, 0, s.fileBrowser, t);
    } else if (s.currentScreen == ScreenType::RACK) {
        const songcore::Instrument& ins = s.project->instruments[static_cast<size_t>(s.currentInstrument)];
        const int                   va  = songcore::va_engine_index(ins.instrumentType);
        RackChrome chrome;
        const AppState::RackState& r = s.rack;
        chrome.button     = r.step >= 0 ? -1 : r.button;
        chrome.playing    = s.isPlaying;
        chrome.armed      = r.armed;
        chrome.recording  = r.armed && s.isPlaying && r.track >= 0;
        chrome.loop       = s.settings.recordLoop != 0;
        chrome.step       = r.step;
        chrome.phrase     = r.stepPhrase;
        chrome.status     = s.statusMessage;
        chrome.statusGood = s.statusSuccess;

        // A step on the panel — PARAM's, or the one that plays — shows its values over the instrument's.
        const songcore::Phrase* phrase = nullptr;
        int                     step   = -1;
        if (r.step >= 0) {
            phrase         = &s.project->phrases[static_cast<size_t>(r.stepPhrase)];
            step           = r.step;
            chrome.changes = static_cast<int>(phrase->steps[static_cast<size_t>(step)].locks.size());
        } else if (s.isPlaying) {
            for (int track = 0; track < 8 && step < 0; ++track) {
                if (r.armed && r.track >= 0 && track != r.track) continue;
                const TrackPlayhead& ph = s.playheads[track];
                if (ph.phraseId < 0 || ph.step < 0) continue;
                const songcore::Phrase& p = s.project->phrases[static_cast<size_t>(ph.phraseId)];
                if (songcore::step_instrument(p, ph.step) != s.currentInstrument) continue;
                phrase = &p;
                step   = ph.step;
            }
        }
        const int cursor = va >= 0 ? s.rackCursor[va] : 0;
        if (step < 0) {
            rack_.draw(c, ins, cursor, t, chrome);
        } else {
            chrome.marked = rack_marks(ins, *phrase, step);
            rack_.draw(c, rack_view(ins, *phrase, step), cursor, t, chrome);
        }
    } else {
        sampleEditor_.draw(c, 0, 0, s.sampleEditor, t);
        if (s.project) draw_stretch_editor(c, s.sampleEditor, s.project->tempo, t);
    }
}

// ─── The top panel: a visualizer, or the guide ───────────────────────────────────────────────────
void TrackerLayout::draw_scope_strip(Canvas& c, const AppState& s) {
    const Theme& t = s.theme;
    if (guide_up(s)) {
        helpPanel_.draw(c, SIDE_SPACER, SCREEN_SPACER, guide_lines(c, s), t);
        return;
    }

    OscilloscopeState os;
    os.waveform = s.waveform;
    os.theme    = t;

    const bool isOctaFull = (t.visualizerType == VisualizerType::OCTA_FULL);
    const bool isOcta     = (t.visualizerType == VisualizerType::OCTA);
    if (isOcta || isOctaFull) os.trackWaveforms = s.trackWaveforms;

    // OCTA_FULL shows all eight lanes; OCTA the tracks with notes in the song, so that no lane comes or
    // goes during play. When stopped, the preview lane is drawn over them.
    if (isOctaFull) {
        os.activeTrackMask = 0xFF;
    } else if (isOcta) {
        int tracks = s.octaTracks;
        if (!tracks && s.project) tracks = songcore::song_note_tracks(*s.project);
        os.activeTrackMask = (tracks ? tracks : s.trackMask) & 0xFF;
        if (!s.isPlaying && s.previewLaneActive) os.activeTrackMask |= (1 << PREVIEW_LANE);
    }

    if (t.visualizerType == VisualizerType::SPECTRUM ||
        t.visualizerType == VisualizerType::SPECTRUM_PEAKS) {
        os.spectrum = s.spectrum;
    }

    oscilloscope_.draw(c, SIDE_SPACER, SCREEN_SPACER, os);
}

// ─── What each screen's module is handed ─────────────────────────────────────────────────────────

namespace {

const songcore::Instrument& current_instrument(const AppState& s) {
    return s.project->instruments[static_cast<size_t>(s.currentInstrument)];
}

DrumPanelState drum_state(const AppState& s) {
    DrumPanelState ds{s.project->phrases[static_cast<size_t>(s.currentPhrase)], current_instrument(s).drum};
    ds.instrument = s.currentInstrument;
    ds.cursor     = s.drumCursor;
    std::copy(std::begin(s.playheads), std::end(s.playheads), std::begin(ds.playheads));
    ds.theme      = s.theme;
    return ds;
}

PhraseEditorState phrase_state(const AppState& s) {
    const songcore::Project& p = *s.project;
    PhraseEditorState ps{p.phrases[static_cast<size_t>(s.currentPhrase)]};
    ps.cursorRow      = s.phraseCursor.row;
    ps.cursorColumn   = s.phraseCursor.column;
    std::copy(std::begin(s.playheads), std::end(s.playheads), std::begin(ps.playheads));
    ps.selectionMode  = s.selection_mode();
    ps.isCellSelected = [&s](int row, int col) { return s.is_cell_selected(row, col); };
    ps.theme          = s.theme;
    ps.project        = &p;   // whether an AUS/AUF cell is live depends on every walk
    // Under NAV = SONG, the chain row and song cell the phrase is seen through; −1 under POOL.
    if (s.settings.navSongRelative) {
        ps.viaChain    = s.currentChain;
        ps.viaChainRow = s.chainCursor.row;
        ps.songRow     = s.songCursor.row;
        ps.songTrack   = pointer_track(s);
    }
    return ps;
}

ParamEditorState param_state(const AppState& s) {
    const songcore::Project& p = *s.project;
    ParamEditorState ps{p.phrases[static_cast<size_t>(s.currentPhrase)]};
    ps.project           = &p;
    ps.cursorRow         = s.paramCursor.row;
    ps.currentInstrument = s.currentInstrument;
    std::copy(std::begin(s.playheads), std::end(s.playheads), std::begin(ps.playheads));
    ps.selectionMode  = s.selection_mode();
    ps.isCellSelected = [&s](int row, int col) { return s.is_cell_selected(row, col); };
    ps.theme          = s.theme;
    return ps;
}

ChainEditorState chain_state(const AppState& s) {
    ChainEditorState cs{s.project->chains[static_cast<size_t>(s.currentChain)]};
    cs.cursorRow      = s.chainCursor.row;
    cs.cursorColumn   = s.chainCursor.column;
    std::copy(std::begin(s.playheads), std::end(s.playheads), std::begin(cs.playheads));
    cs.selectionMode  = s.selection_mode();
    cs.isCellSelected = [&s](int row, int col) { return s.is_cell_selected(row, col); };
    cs.theme          = s.theme;
    if (s.settings.navSongRelative) {
        cs.songRow   = s.songCursor.row;
        cs.songTrack = pointer_track(s);
    }
    return cs;
}

SongEditorState song_state(const AppState& s) {
    SongEditorState ss{*s.project};
    ss.cursorRow      = s.songCursor.row;
    ss.cursorTrack    = s.songCursor.column;
    ss.scrollPosition = s.songScrollPosition;
    std::copy(std::begin(s.playheads), std::end(s.playheads), std::begin(ss.playheads));
    ss.liveMode       = s.liveMode;
    std::copy(std::begin(s.liveQueue), std::end(s.liveQueue), std::begin(ss.liveQueue));
    ss.blinkPhaseMs   = s.blinkPhaseMs;
    ss.selectionMode  = s.selection_mode();
    ss.isCellSelected = [&s](int row, int col) { return s.is_cell_selected(row, col); };
    ss.theme          = s.theme;
    return ss;
}

TableState table_state(const AppState& s) {
    TableState ts{s.project->tables[static_cast<size_t>(s.currentTable)]};
    ts.cursorRow    = s.tableCursor.row;
    ts.cursorColumn = s.tableCursor.column;
    for (int l = 0; l < TABLE_LANES; ++l) ts.playbackRows[l] = s.tablePlaybackRows[l];
    // The instrument's tic rate: one table can run at two speeds under two instruments.
    ts.ticRate        = current_instrument(s).tableTicRate;
    ts.selectionMode  = s.selection_mode();
    ts.isCellSelected = [&s](int row, int col) { return s.is_cell_selected(row, col); };
    ts.theme          = s.theme;
    return ts;
}

GrooveState groove_state(const AppState& s) {
    GrooveState gs{s.project->grooves[static_cast<size_t>(s.currentGroove)]};
    gs.cursorRow    = s.grooveCursor.row;
    gs.cursorColumn = s.grooveCursor.column;
    gs.panelRow     = s.groovePanel.row;
    gs.panelColumn  = s.groovePanel.column;
    gs.quantize     = s.grooveQuantize;
    gs.preset       = s.presetRows[static_cast<size_t>(PresetRow::GROOVE)];
    gs.theme        = s.theme;
    return gs;
}

ScaleState scale_state(const AppState& s) {
    ScaleState cs{s.project->scales[static_cast<size_t>(s.currentScale)]};
    cs.key          = s.project->scaleKey;
    cs.cursorRow    = s.scaleCursor.row;
    cs.cursorColumn = s.scaleCursor.column;
    cs.preset       = s.presetRows[static_cast<size_t>(PresetRow::SCALE)];
    // The pitch classes sounding now, from the voices (the sequencer runs ahead), all tracks in one mask.
    for (int i = 0; i < 8; ++i) {
        const songcore::Note n = s.trackNotes[i];
        if (n == songcore::Note::EMPTY()) continue;
        const int midi = songcore::note_to_midi(n);
        if (midi >= 0) cs.soundingMask |= 1u << songcore::scale_mod12(midi);
    }
    cs.theme = s.theme;
    return cs;
}

InstrumentEditorState instrument_state(const AppState& s) {
    InstrumentEditorState is{current_instrument(s)};
    is.cursorRow     = s.instrumentCursor.row;
    is.cursorColumn  = s.instrumentCursor.column;
    is.sfPresetName  = s.sfPresetName;
    is.sfPresetCount = s.sfPresetCount;
    is.sfPresetIndex = s.sfPresetIndex;
    is.fmPatchIndex  = s.fmPatchIndex;
    is.fmPatchCount  = s.fmPatchCount;
    is.synthArt      = s.settings.synthArt;
    is.synthArtKeys  = s.synthArtKeys;
    is.theme         = s.theme;
    return is;
}

InstrumentPoolState pool_state(const AppState& s) {
    InstrumentPoolState ps{*s.project};
    ps.selectedInstrument = s.currentInstrument;   // its cursor ROW is the selected instrument itself
    ps.cursorColumn       = s.poolCursorColumn;
    ps.sampleRamBytes     = s.sampleRamBytes;
    ps.caps               = s.caps;
    ps.theme              = s.theme;
    return ps;
}

ModulationState mods_state(const AppState& s) {
    ModulationState ms{current_instrument(s)};
    ms.cursorRow  = s.modCursorRow;
    ms.cursorPair = s.modCursorPair;
    ms.cursorSide = s.modCursorSide;
    ms.theme      = s.theme;
    return ms;
}

MixerState mixer_state(const AppState& s) {
    MixerState xs{*s.project};
    xs.cursorColumn   = s.mixerCursorColumn;
    xs.mixerMasterRow = s.mixerMasterRow;
    xs.trackPeaks     = s.trackPeaks;
    xs.masterPeaks    = s.masterPeaks;
    xs.reverbPeaks    = &s.sendPeaks[0];
    xs.delayPeaks     = &s.sendPeaks[2];
    xs.busPeaks       = s.busPeaks;
    xs.peaksVersion   = s.peaksVersion;
    xs.engineLoad     = s.audioLoad.meanLoad;
    xs.busBudget      = s.caps.busBudget;
    xs.theme          = s.theme;
    return xs;
}

EffectState effects_state(const AppState& s) {
    EffectState es{*s.project};
    es.cursorRow  = s.effectsCursorRow;
    es.instrument = s.currentInstrument;
    es.reverb    = s.presetRows[static_cast<size_t>(PresetRow::REVERB)];
    es.delay     = s.presetRows[static_cast<size_t>(PresetRow::DELAY)];
    es.theme     = s.theme;
    return es;
}

ProjectState project_state(const AppState& s) {
    ProjectState prs{*s.project};
    prs.cursorRow      = s.projectCursor.row;
    prs.cursorColumn   = s.projectCursor.column;
    prs.isRendering    = s.isRendering;
    prs.renderProgress = s.renderProgress;
    prs.tapeOn         = s.tapeOn;
    prs.isCollecting    = s.isCollecting;
    prs.collectProgress = s.collectProgress;
    prs.sampleRamBytes = s.sampleRamBytes;
    prs.freeRamBytes   = s.freeRamBytes;
    prs.caps           = s.caps;
    prs.theme          = s.theme;
    return prs;
}

SettingsState settings_state(const AppState& s) {
    SettingsState ss{s.settings};
    ss.cursorRow    = s.settingsCursor.row;
    ss.cursorColumn = s.settingsCursor.column;
    ss.layoutText   = s.layoutText;
    ss.skinText     = s.skinText;
    ss.overlayText  = s.overlayText;
    ss.audioOutText = s.audioOutText;
    ss.audioBufferText = s.audioBufferText;
    ss.appVersion   = s.appVersion;
    ss.appBuild     = s.appBuild;
    ss.themeName    = s.theme.name;
    ss.caps         = s.caps;
    ss.theme        = s.theme;
    return ss;
}

MidiState midi_state(const AppState& s) {
    MidiState ms{*s.project, s.settings, s.midiOutDeviceNames, s.midiInDeviceNames};
    ms.lastCcChannel = s.midiInCcChannel;
    ms.clockBpm      = s.midiClockBpm;
    ms.cursorRow     = s.midiCursor.row;
    ms.cursorColumn  = s.midiCursor.column;
    ms.deviceIndex   = s.midiOutDeviceIndex;
    ms.inDeviceIndex = s.midiInDeviceIndex;
    ms.outOpenName   = s.midiOutOpenName;
    ms.inOpenName    = s.midiInOpenName;
    ms.autoOffsetMs  = s.midiAutoOffsetMs;
    ms.audioLoad     = s.audioLoad;
    ms.statusText    = s.midiStatusText;
    ms.caps          = s.caps;
    ms.theme         = s.theme;
    return ms;
}

MidiMapState midi_map_state(const AppState& s) {
    MidiMapState mm{*s.project};
    mm.cursorRow    = s.midiMapCursor.row;
    mm.cursorColumn = s.midiMapCursor.column;
    mm.theme        = s.theme;
    return mm;
}

MidiFeelState midi_feel_state(const AppState& s) {
    MidiFeelState fs{*s.project};
    fs.stats        = s.feelStats;
    fs.startRow     = s.feelStartRow;
    fs.cursorRow    = s.feelCursor.row;
    fs.cursorColumn = s.feelCursor.column;
    fs.held         = s.feelHeld;
    fs.theme        = s.theme;
    return fs;
}

EqState eq_state(const AppState& s) {
    EqState es{*s.project};
    es.slotIndex     = s.eq.slotIndex;
    es.cursorRow     = s.eq.cursorRow;
    es.caller        = s.eq.caller;
    es.spectrum      = s.eqSpectrum;
    es.spectrumCount = s.eqSpectrumCount;
    es.sampleRate    = static_cast<float>(s.eqSampleRate);
    es.theme         = s.theme;
    return es;
}

ThemeState theme_state(const AppState& s) {
    ThemeState ts;
    ts.theme  = s.theme;
    ts.editor = s.themeEditor;
    return ts;
}

}  // namespace

// ─── The editor, left of the right bar ───────────────────────────────────────────────────────────
// The EQ and theme editors replace the module but leave the furniture: the scope keeps moving under them.
void TrackerLayout::draw_editor(Canvas& c, const AppState& s) {
    Canvas::ClipScope clip(c, 0, 0, EDITOR_CLIP_RIGHT, DESIGN_H);
    const int         x = SIDE_SPACER;
    const int         y = EDITOR_Y;

    if (s.eq.isOpen) {
        eq_.draw(c, x, y, eq_state(s));
        return;
    }
    if (theme_editor_up(s)) {
        themeEditor_.draw(c, x, y, theme_state(s));
        return;
    }

    if (s.arp.isOpen) {
        const songcore::ArpSettings& arp = s.settings.arp;
        ArpEditorState e = s.arp;
        if (s.project) {
            const songcore::InstrumentType type = s.project->instruments[static_cast<size_t>(arp.instrument)].instrumentType;
            e.noChords = arp_plays_no_chords(type);
        }
        draw_arp_editor(c, x, y, e, arp, static_cast<songcore::ArpModel>(s.settings.arpModel), s.currentPhrase,
                        s.theme);
        return;
    }

    switch (s.currentScreen) {
        case ScreenType::PHRASE:     phraseEditor_.draw(c, x, y, phrase_state(s)); break;
        case ScreenType::PARAM:      paramEditor_.draw(c, x, y, param_state(s)); break;
        case ScreenType::CHAIN:      chainEditor_.draw(c, x, y, chain_state(s)); break;
        case ScreenType::SONG:       songEditor_.draw(c, x, y, song_state(s)); break;
        case ScreenType::TABLE:      tableModule_.draw(c, x, y, table_state(s)); break;
        case ScreenType::GROOVE:     grooveModule_.draw(c, x, y, groove_state(s)); break;
        case ScreenType::SCALE:      scaleModule_.draw(c, x, y, scale_state(s)); break;
        case ScreenType::INSTRUMENT: instrumentEditor_.draw(c, x, y, instrument_state(s)); break;
        case ScreenType::BOOM:       drumPanel_.draw(c, x, y, drum_state(s)); break;
        case ScreenType::INST_POOL:  instrumentPool_.draw(c, x, y, pool_state(s)); break;
        case ScreenType::MODS:       modulation_.draw(c, x, y, mods_state(s)); break;
        case ScreenType::MIXER:      mixer_.draw(c, x, y, mixer_state(s)); break;
        case ScreenType::EFFECTS:    effects_.draw(c, x, y, effects_state(s)); break;
        case ScreenType::PROJECT:    project_.draw(c, x, y, project_state(s)); break;
        case ScreenType::SETTINGS:   settings_.draw(c, x, y, settings_state(s)); break;
        case ScreenType::MIDI:       midi_.draw(c, x, y, midi_state(s)); break;
        case ScreenType::MIDI_MAP:   midiMap_.draw(c, x, y, midi_map_state(s)); break;
        case ScreenType::MIDI_FEEL:  midiFeel_.draw(c, x, y, midi_feel_state(s)); break;
        default:                     draw_placeholder(c, x, y, s.currentScreen, s.theme); break;
    }
}

// The boxes over everything, the bottom of the stack first, so the one that owns the buttons is on top.
// The rest are drawn in their own places: THEME and EQ in the editor's, STRETCH and ARE YOU SURE? by the
// sample editor, the full help and the load strip over the button locks (`draw`).
void TrackerLayout::draw_overlays(Canvas& c, const AppState& s) {
    const Theme& t = s.theme;
    for (size_t i = overlays_drawn_end(s); i-- > 0;) {
        if (!OVERLAYS[i].up(s)) continue;
        switch (OVERLAYS[i].id) {
            case Overlay::MAP_PICKER:
                draw_map_picker(c, s.mapPicker, t);
                draw_popup_guide(c, s);
                break;
            case Overlay::FOLDER_PICKER: draw_folder_picker(c, s.folderPicker, t); break;
            case Overlay::INSTRUMENT_PICKER:
                if (s.project) draw_instrument_picker(c, s.instrumentPicker, s.project->instruments, t);
                break;
            case Overlay::SF_PRESET_PICKER:
                draw_sf_preset_picker(c, s.sfPresetPicker, t);
                break;
            case Overlay::MACRO_MODEL_PICKER: draw_macro_model_picker(c, s.macroModelPicker, t); break;
            case Overlay::FX_HELPER:
                draw_fx_helper(c, s.fxHelper, t);
                draw_popup_guide(c, s);
                break;
            case Overlay::SEND:
                draw_send_editor(c, s.sendEditor, effects_state(s));
                // Its cells have a guide of their own.
                draw_popup_guide(c, s);
                break;
            case Overlay::QWERTY:        qwerty_.draw(c, s.qwerty, t); break;
            case Overlay::RENDER_DIALOG:
                draw_render_dialog(c, s.renderDialog, *s.project, s.isRendering, s.renderProgress, t);
                draw_popup_guide(c, s);
                break;
            case Overlay::TAKE:
                draw_take_dialog(c, s.take, t);
                draw_popup_guide(c, s);
                break;
            case Overlay::CONFIRM: draw_confirm_dialog(c, s.confirm, t); break;
            case Overlay::TABLETOP:
                tabletop::draw(c, {*s.project, s.tabletop, t, s.playheads, s.isPlaying, s.liveQueue, s.blinkPhaseMs,
                              s.trackPeaks, s.masterPeaks, s.caps.midi, s.caps.busBudget,
                              s.tapeOn ? s.tapeSeconds : -1, s.settings.metronomeEnabled,
                              s.sendPeaks, s.busPeaks});
                break;
            default: break;
        }
    }
}

// Again, over the strip the popup's backdrop just dimmed.
void TrackerLayout::draw_popup_guide(Canvas& c, const AppState& s) {
    if (guide_up(s)) helpPanel_.draw(c, SIDE_SPACER, SCREEN_SPACER, guide_lines(c, s), s.theme);
}

bool TrackerLayout::has_falling_meters(const AppState& s) const {
    if (!s.project) return false;

    // The EQ editor's panel, asked what it last drew.
    if (s.eq.isOpen && !eq_.spectrum_at_rest()) return true;

    // ⚠️ Only when the mixer is drawn: under an overlay a falling marker never ages and the loop pins
    // at 60 Hz.
    if (s.currentScreen == ScreenType::MIXER && !overlay_in_editor(s) && !mixer_.peaks_at_rest())
        return true;

    // TABLETOP's desk, until its meters have fallen.
    if (s.tabletop.open && s.tabletop.desk()) {
        for (const float peak : s.trackPeaks)
            if (peak > 0.01f) return true;
        if (s.masterPeaks[0] > 0.01f || s.masterPeaks[1] > 0.01f) return true;
        for (const float peak : s.sendPeaks)
            if (peak > 0.01f) return true;
        for (const float peak : s.busPeaks)
            if (peak > 0.01f) return true;
    }

    // The SPECTRUM bars, likewise only while drawn.
    if (guide_up(s)) return false;
    const VisualizerType vt = s.theme.visualizerType;
    if (vt != VisualizerType::SPECTRUM && vt != VisualizerType::SPECTRUM_PEAKS) return false;
    return !full_screen_module(s) && !oscilloscope_.bars_at_rest();
}

// ─── The status line, top-left of the scope strip ────────────────────────────────────────────────
// The strip's two text rows sit either side of its centre line, 3 px clear of it: a 15 px capital
// ends 3 px above the line on the first, starts 3 px below it on the second.
void TrackerLayout::draw_status_line(Canvas& c, const AppState& s) const {
    if (s.statusMessage.empty()) return;

    const std::string text =
        Canvas::clip_text(status_text(c, s.statusMessage, s.statusNameAt), STATUS_MAX_CHARS);
    const Argb        color = s.statusSuccess ? s.theme.vizWave : 0xFFFF0000;
    c.text(text, SIDE_SPACER + 10, STRIP_ROW_1, color);
}

// ─── The selection scope ("SEL:ROW") over the clipboard ("PHR:2x3"), top-right of the strip ──────
void TrackerLayout::draw_selection_clipboard(Canvas& c, const AppState& s) const {
    const std::string sel  = s.selection.info();
    const std::string clip = s.clipboard ? s.clipboard->info() : std::string();
    if (sel.empty() && clip.empty()) return;

    const int x = SIDE_SPACER + OscilloscopeModule::WIDTH - 150;
    if (!sel.empty())
        c.label(sel, x, STRIP_ROW_1, s.theme.vizWave);
    if (!clip.empty())
        c.label(clip, x, sel.empty() ? STRIP_ROW_1 : STRIP_ROW_2, s.theme.textTitle);
}

// ─── ONE HAND: the locked buttons, boxed; one about to lock, plain ──────────────────────────────
// Each letter has its own place, so a lock never moves the others. Under the note monitor, or at the
// right on the full-screen modules, which have no right bar: the file browser's path line, the
// sample editor's empty row under SELECTION.
void TrackerLayout::draw_button_locks(Canvas& c, const AppState& s) const {
    if (!s.buttonsLocked && !s.buttonsLocking) return;
    static constexpr struct { Button button; const char* letter; } SLOTS[] = {
        {Button::A, "A"}, {Button::B, "B"}, {Button::L_SHIFT, "L"}, {Button::R_SHIFT, "R"},
        {Button::SELECT, "S"},
    };
    static constexpr int SLOT_W = 23;   // five fill the right bar; a box each, with a gap between
    const bool full = full_screen_module(s);
    const int  x0   = full ? DESIGN_W - SIDE_SPACER - 5 * SLOT_W : RIGHT_BAR_X;
    const int  y    = !full ? EDITOR_Y + HEADER_Y + 10 * ROW_HEIGHT + 10
                    : s.currentScreen == ScreenType::SAMPLE_EDITOR
                        ? SampleEditorModule::row_y(SampleRow::SELECTION) + ROW_HEIGHT
                    : guide_held(s) ? SCREEN_SPACER + HelpPanelModule::HEIGHT   // clear of the names
                        : SCREEN_SPACER + ROW_HEIGHT;
    for (int i = 0; i < 5; ++i) {
        const uint16_t bit = static_cast<uint16_t>(1u << static_cast<int>(SLOTS[i].button));
        const int      x   = x0 + i * SLOT_W + 3;
        if (s.buttonsLocked & bit) {
            c.fill_rect(x - 2, y, CHAR_W + 2, ROW_HEIGHT, s.theme.vizWave);
            c.label(SLOTS[i].letter, x, y + TEXT_PADDING, s.theme.background);
        } else if (s.buttonsLocking & bit) {
            c.label(SLOTS[i].letter, x, y + TEXT_PADDING, s.theme.vizWave);
        }
    }
}

void TrackerLayout::draw_right_bar(Canvas& c, const AppState& s) const {
    const Theme&             t = s.theme;
    const songcore::Project& p = *s.project;

    // On the editors' column header row.
    const int bpmRowY  = EDITOR_Y + HEADER_Y;  // 117
    const int bpmTextY = bpmRowY + TEXT_PADDING;      // 120

    c.label("T>", RIGHT_BAR_X + 2, bpmTextY, t.textEmpty);
    // What plays: a leading clock's tempo, else the song's.
    c.text(std::to_string(songcore::tempo_in_force(p)), RIGHT_BAR_X + 2 + 34, bpmTextY, t.textValue);

    // The note monitor: a blank row, then "1  C-4" per track.
    const int trackRowsStartY = bpmRowY + ROW_HEIGHT + ROW_HEIGHT;  // 159
    for (int i = 0; i < 8; ++i) {
        const int            textY = trackRowsStartY + (i * ROW_HEIGHT) + TEXT_PADDING;
        const songcore::Note note  = s.trackNotes[i];
        const bool           empty = (note == songcore::Note::EMPTY());

        c.text(std::to_string(i + 1), RIGHT_BAR_X + 2, textY, t.textParam);
        c.text(note_name(note), RIGHT_BAR_X + 2 + 34, textY, empty ? t.textEmpty : t.textValue);
    }

    NavigationMapState ns;
    // PARAM lights PHRASE. BOOM's panel is off the grid: the map shows INSTRUMENT, where it was opened.
    const ScreenType at  = nav_state_of(s).currentScreen;
    ns.currentScreen      = at == ScreenType::BOOM ? ScreenType::INSTRUMENT : at;
    ns.sourceColumn       = s.previousColumn;
    ns.instrumentFromPool = s.instrumentFromPool;
    ns.rHeld              = s.rHeld;
    ns.theme              = t;
    // TABLETOP's own letters: on its screens, and on PROJECT when R+D-PAD went there from it.
    MapLetters letters;
    if (s.tabletop.open || (s.tabletop.away && s.currentScreen == ScreenType::PROJECT)) {
        letters    = tabletop_map(s);
        ns.letters = &letters;
    }
    navigationMap_.draw(c, RIGHT_BAR_X, DESIGN_H - NavigationMapModule::HEIGHT - SCREEN_SPACER, ns);
}

void TrackerLayout::draw_placeholder(Canvas& c, int x, int y, ScreenType screen,
                                     const Theme& t) const {
    c.fill_rect(x, y, OscilloscopeModule::WIDTH, 392, t.background);

    c.label(screen_label(screen), x + 20, y + TEXT_PADDING, t.textTitle);

    const std::string message = c.cased("COMING SOON");
    const int         msgW    = c.text_width(message);
    c.text(message, x + (OscilloscopeModule::WIDTH - msgW) / 2, y + 180, t.textEmpty);
}

}  // namespace pt::ui
