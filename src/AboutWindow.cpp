#include "AboutWindow.hpp"
#include "widgets/Widgets.hpp"
#include "Registry.hpp"

#include <gdkmm/clipboard.h>
#include <gdkmm/display.h>
#include <giomm/resource.h>
#include <glibmm/miscutils.h>
#include <gtkmm/box.h>
#include <gtkmm/button.h>
#include <gtkmm/enums.h>
#include <gtkmm/headerbar.h>
#include <gtkmm/label.h>
#include <gtkmm/linkbutton.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/stack.h>
#include <gtkmm/stackswitcher.h>
#include <gtkmm/version.h>

#include <sys/utsname.h>

#include <string>

#ifndef BENOIT_VERSION
#define BENOIT_VERSION "dev"
#endif

namespace benoit {

namespace {
Gtk::Label* text_label(const std::string& markup, bool dim = false) {
    auto* l = Gtk::make_managed<Gtk::Label>();
    l->set_markup(markup);
    l->set_wrap(true);
    l->set_max_width_chars(52);
    l->set_justify(Gtk::Justification::CENTER);
    if (dim) l->add_css_class("dim-label");
    return l;
}

Gtk::Box* tab_box() {
    auto* b = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 10);
    b->set_margin(24);
    return b;
}

Gtk::ScrolledWindow* scrolled(Gtk::Widget& child) {
    auto* scroll = Gtk::make_managed<Gtk::ScrolledWindow>();
    scroll->set_child(child);
    scroll->set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
    return scroll;
}
}  // namespace

AboutWindow::AboutWindow(Gtk::Window& parent) {
    set_name("shell.about");
    registry::add("shell.about", this);

    set_title("About Benoit");
    set_modal(true);
    set_resizable(true);
    set_default_size(520, 580);
    set_transient_for(parent);
    set_hide_on_close(true);   // singleton: X hides, never destructs mid-session

    auto* stack = Gtk::make_managed<Gtk::Stack>();
    stack->set_transition_type(Gtk::StackTransitionType::CROSSFADE);
    auto* hb = Gtk::make_managed<Gtk::HeaderBar>();
    hb->set_show_title_buttons(true);
    auto* switcher = Gtk::make_managed<Gtk::StackSwitcher>();
    switcher->set_stack(*stack);
    hb->set_title_widget(*switcher);
    set_titlebar(*hb);

    // ── About ───────────────────────────────────────────────────────────────
    {
        auto* page = tab_box();
        page->set_valign(Gtk::Align::CENTER);
        auto* logo = Gtk::make_managed<widgets::Image>(widgets::unregistered, "shell.about.logo");
        logo->set_from_icon_name("io.github.scott8420.Benoit");   // the colour icon, from the bundle
        logo->set_pixel_size(128);
        page->append(*logo);
        page->append(*text_label("<span size='xx-large' weight='heavy'>Benoit</span>"));
        page->append(*text_label("Version " BENOIT_VERSION, true));
        page->append(*text_label(
            "A fractal workshop. Explore the Mandelbrot and Julia sets live, turn a photo "
            "into a fractal, grow fractal landscapes to fly through, and paint nebulas among the stars."));
        page->append(*text_label("<i>Named for Benoit Mandelbrot (1924 to 2010).</i>", true));
        auto* link = Gtk::make_managed<Gtk::LinkButton>("https://scott8420.github.io/apps/benoit/",
                                                        "scott8420.github.io/apps/benoit");
        page->append(*link);
        stack->add(*page, "about", "About");
    }

    // ── Credits ─────────────────────────────────────────────────────────────
    {
        auto* page = tab_box();
        page->append(*text_label("<b>Made by</b>\nScott"));
        page->append(*text_label("<b>Written with</b>\nClaude (Anthropic)"));
        page->append(*text_label(
            "<b>Built on</b>\n"
            "GTK 4 and gtkmm 4 (LGPL-2.1+)\n"
            "libepoxy (MIT)\n"
            "spdlog (MIT)\n"
            "nlohmann/json (MIT)\n"
            "FFmpeg, if installed, for flight videos"));
        page->append(*text_label(
            "<b>Ideas from</b>\n"
            "Benoit Mandelbrot: the set, and fractal mountains\n"
            "Michael Barnsley: the collage theorem and the chaos game\n"
            "Arnaud Jacquin: fractal image compression\n"
            "F. Kenton Musgrave: ridged multifractal terrain\n"
            "Jarke van Wijk and Wim Nuij: smooth zooming and panning\n"
            "Nobuyuki Otsu: the threshold that finds a photo's subject"));
        page->append(*text_label("<b>Started from</b>\nCairn, Scott's gtkmm starter"));
        stack->add(*scrolled(*page), "credits", "Credits");
    }

    // ── Licence ─────────────────────────────────────────────────────────────
    {
        std::string licence = "MIT";
        try {
            auto bytes = Gio::Resource::lookup_data_global("/io/github/scott8420/Benoit/LICENSE");
            gsize n = 0;
            const auto* data = static_cast<const char*>(bytes->get_data(n));
            licence.assign(data, n);
        } catch (const Glib::Error&) {}
        // The file is hard-wrapped; join each paragraph back into one line so
        // the label wraps it to the window instead of twice.
        std::string flowed;
        for (std::size_t i = 0; i < licence.size(); ++i) {
            const char c = licence[i];
            const bool single_nl = c == '\n'
                && (i + 1 < licence.size() && licence[i + 1] != '\n')
                && (i > 0 && licence[i - 1] != '\n');
            flowed += single_nl ? ' ' : c;
        }
        auto* page = tab_box();
        auto* l = Gtk::make_managed<Gtk::Label>(flowed);
        l->set_wrap(true);
        l->set_xalign(0.0f);
        l->set_selectable(true);
        page->append(*l);
        stack->add(*scrolled(*page), "licence", "Licence");
    }

    // ── System ──────────────────────────────────────────────────────────────
    {
        auto* page = tab_box();
        m_system = Gtk::make_managed<Gtk::Label>();
        m_system->set_xalign(0.0f);
        m_system->set_selectable(true);
        m_system->set_wrap(true);
        m_system->set_wrap_mode(Pango::WrapMode::WORD_CHAR);
        m_system->add_css_class("monospace");
        page->append(*m_system);
        auto* copy = Gtk::make_managed<Gtk::Button>("Copy");
        copy->set_tooltip_text("Copy all of it, for a bug report");
        copy->set_halign(Gtk::Align::START);
        copy->signal_clicked().connect([this] {
            if (auto display = Gdk::Display::get_default())
                display->get_clipboard()->set_text(m_system->get_text());
        });
        page->append(*copy);
        stack->add(*scrolled(*page), "system", "System");
    }

    signal_show().connect([this] { refresh_system(); });
    set_child(*stack);
}

void AboutWindow::refresh_system() {
    std::string s;
    const auto line = [&s](const std::string& k, const std::string& v) { s += k + ": " + v + "\n"; };

    line("Benoit", BENOIT_VERSION);
    line("GTK", std::to_string(gtk_get_major_version()) + "." + std::to_string(gtk_get_minor_version()) + "." +
                    std::to_string(gtk_get_micro_version()));
    line("gtkmm", std::to_string(GTKMM_MAJOR_VERSION) + "." + std::to_string(GTKMM_MINOR_VERSION) + "." +
                      std::to_string(GTKMM_MICRO_VERSION));
    struct utsname u {};
    if (uname(&u) == 0) line("Kernel", std::string(u.sysname) + " " + u.release + " " + u.machine);
    const std::string session = Glib::getenv("XDG_SESSION_TYPE");
    line("Session", session.empty() ? "?" : session);
    const std::string ffmpeg = Glib::find_program_in_path("ffmpeg");
    line("ffmpeg", ffmpeg.empty() ? "not found (flights export as frames only)" : ffmpeg);
    line("Recent files", Glib::get_user_config_dir() + "/benoit/recent.json");
    m_system->set_text(s);
}

AboutWindow::~AboutWindow() {
    registry::remove(this);
}

}  // namespace benoit
