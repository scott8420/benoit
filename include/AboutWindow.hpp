#pragma once
#include <gtkmm/window.h>

// ─────────────────────────────────────────────────────────────────────────────
// AboutWindow -- Benoit's About box (s017: "the about is not real" -- the
// Cairn seed's placeholder text replaced by a real one). A custom Gtk::Window
// (Gtk::AboutDialog is deprecated in GTK4), opened as a hide-on-close
// singleton: built once, the X hides it, it never destructs mid-session.
//
// Tabs (a Gtk::Stack with a switcher in the header):
//   About    the colour logo, version, what it is, the project link
//   Credits  who made it, what it is built on, whose ideas it draws
//   Licence  the MIT licence, from the bundled LICENSE
//   System   versions, the session, ffmpeg, the files -- with Copy, for
//            bug reports. Refreshed each time the window is shown.
// ─────────────────────────────────────────────────────────────────────────────
namespace Gtk { class Label; }

namespace benoit {

class AboutWindow : public Gtk::Window {
public:
    explicit AboutWindow(Gtk::Window& parent);
    ~AboutWindow() override;

private:
    void refresh_system();          // the System tab's text, now
    Gtk::Label* m_system = nullptr; // managed by the stack
};

}  // namespace benoit
