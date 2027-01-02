#pragma once

// A page that is not a screen of the tracker map, with a grid and buttons of its own. Today: TABLETOP
// (native/tabletop/page.cpp). The shared code asks it through these two interfaces and does not read
// its state (docs/SPLIT-TABLETOP.md).

#include <memory>

#include "ui/dispatch/gesture.h"
#include "ui/help_topic.h"
#include "ui/modules/confirm_dialog.h"
#include "ui/modules/navigation_map.h"
#include "ui/screen.h"

namespace pt::tabletop {
struct State;
}

namespace pt::ui {

struct AppState;

// What the screen shows of it. Lives in AppState, with its state.
class Page {
  public:
    virtual ~Page() = default;
    virtual std::unique_ptr<Page> clone() const            = 0;
    virtual void                  assign(const Page& from) = 0;   // from a page of the same kind

    virtual bool        open() const = 0;        // in the editor's place, and the buttons are its own
    virtual bool        meters() const = 0;      // its track and master meters are on screen
    virtual bool        manual_up() const = 0;   // it shows text that takes the guide's place
    virtual const char* name() const = 0;        // for the performance log
    // Where R+D-PAD goes from `screen`, above the page; null where the tracker's map applies.
    virtual const char* moves_above(ScreenType screen) const = 0;
    virtual bool        letters_above() const = 0;   // its map's letters stay on PROJECT above it
    virtual void        new_song() = 0;              // what it holds of the last song goes

    virtual void      draw(Canvas& c, const AppState& s) const = 0;
    virtual HelpTopic help_topic(const AppState& s) const = 0;
    virtual HelpTopic help_screen(const AppState& s) const = 0;
    virtual MapLetters map_letters(const AppState& s) const = 0;
};

// Its buttons. The dispatcher has it (ui/dispatch/layers/tabletop_page.cpp).
class PageInput {
  public:
    virtual GestureResult handle(Gesture g) = 0;   // while it is open
    virtual bool          above() const = 0;       // on PROJECT or SETTINGS, above it
    virtual void          come_back() = 0;         // down from PROJECT
    virtual void          help_manual() = 0;       // SELECT on its help
    virtual void          mute_targets(int (&out)[8], int& count) const = 0;   // the tracks of R+A, R+B
    virtual void          confirmed(ConfirmDialogState::Kind kind) = 0;        // YES to its question

  protected:
    ~PageInput() = default;
};

std::unique_ptr<Page> make_tabletop_page();

}  // namespace pt::ui

namespace pt::tabletop {

State& state_of(pt::ui::Page& page);

}  // namespace pt::tabletop

namespace pt::ui {

// AppState's base: the page and TABLETOP's state, which the page holds. A copy copies the state.
struct PageSlot {
    std::unique_ptr<Page> page     = make_tabletop_page();
    pt::tabletop::State&  tabletop = pt::tabletop::state_of(*page);   // native/tabletop/state.h

    PageSlot() = default;
    PageSlot(const PageSlot& from) : page(from.page->clone()) {}
    PageSlot& operator=(const PageSlot& from) {
        page->assign(*from.page);
        return *this;
    }
};

}  // namespace pt::ui
