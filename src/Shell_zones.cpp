#include "Shell.hpp"
#include "Log.hpp"
#include "core/Palette.hpp"

#include <gtkmm/headerbar.h>
#include <gtkmm/label.h>
#include <gtkmm/stringlist.h>
#include <gtkmm/gestureclick.h>
#include <gtkmm/scrolledwindow.h>
#include <gtkmm/separator.h>

// Shell_zones.cpp -- ZONES. Construction of the named regions: the header bar
// and its controls, the canvas with its overlays, the drawers, the menu model.

namespace benoit {

void Shell::build_shell() {  // zone: window + header + canvas
    set_title("Benoit");
    set_default_size(1000, 680);
    build_header();

    // The GPU view is the base; the CPU canvas floats over it and takes the
    // input; the readout floats bottom-left.
    m_overlay.set_child(m_gpu);
    m_overlay.add_overlay(m_explorer);
    m_overlay.set_hexpand(true);
    m_overlay.set_vexpand(true);
    m_status.add_css_class("explorer-status");
    m_status.set_halign(Gtk::Align::START);
    m_status.set_valign(Gtk::Align::END);
    m_status.set_margin(10);
    m_status.set_can_target(false);   // the pointer goes through to the canvas
    m_overlay.add_overlay(m_status);
    m_overlay.add_overlay(m_preview);
    // s019: the render indicator, top-right; shown only once a render has
    // taken a moment, so quick pictures never flash it.
    {
        auto row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
        row->append(m_busy_spin);
        row->append(m_busy_text);
        m_busy_box.append(*row);
        m_busy_bar.set_size_request(150, -1);
        m_busy_box.append(m_busy_bar);
        m_busy_box.add_css_class("explorer-status");
        m_busy_box.set_halign(Gtk::Align::END);
        m_busy_box.set_valign(Gtk::Align::START);
        m_busy_box.set_margin(10);
        m_busy_box.set_can_target(false);
        m_busy_box.set_visible(false);
        m_overlay.add_overlay(m_busy_box);
        m_busy_tick = Glib::signal_timeout().connect(sigc::mem_fun(*this, &Shell::on_busy_tick), 120);
    }

    build_drawers();
    set_child(m_overlay);
}

void Shell::build_header() {  // zone: family / palette / iterations / home / undo
    auto header = Gtk::make_managed<Gtk::HeaderBar>();

    m_logo_button.set_icon_name("benoit-logo-symbolic");
    m_logo_button.set_has_frame(false);
    m_logo_button.set_tooltip_text("About Benoit");
    m_logo_button.set_action_name("win.about");
    header->pack_start(m_logo_button);

    // Family: the list comes from core::families(), so a family added there
    // shows up here with no second list to keep in step.
    {
        std::vector<Glib::ustring> names;
        for (auto f : core::families()) names.emplace_back(std::string(core::family_name(f)));
        m_family.set_model(Gtk::StringList::create(names));
        m_family.set_tooltip_text("Fractal family");
        m_family.property_selected().signal_changed().connect(sigc::mem_fun(*this, &Shell::on_family));
        header->pack_start(m_family);
    }
    {
        std::vector<Glib::ustring> names;
        for (const auto& p : core::palettes()) names.emplace_back(p.name);
        names.emplace_back("Custom");   // shown when the palette has been edited
        m_palette.set_model(Gtk::StringList::create(names));
        m_palette.set_tooltip_text("Palette");
        m_palette.property_selected().signal_changed().connect(sigc::mem_fun(*this, &Shell::on_palette));
        // s004: the editor, in a popover off a button beside the list.
        m_palette_button.set_icon_name("applications-graphics-symbolic");
        m_palette_button.set_tooltip_text("Edit the palette");
        m_palette_button.set_popover(m_palette_editor);
        auto pal_box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL);
        pal_box->add_css_class("linked");
        pal_box->append(m_palette);
        pal_box->append(m_palette_button);
        header->pack_start(*pal_box);
    }
    // s005: the photo and its orbit trap.
    m_photo_button.set_icon_name("image-x-generic-symbolic");
    m_photo_button.set_tooltip_text("Photo -- weave a picture into the fractal");
    m_photo_button.set_popover(m_photo_panel);
    header->pack_start(m_photo_button);
    // s006: the IFS family's maps.
    m_ifs_button.set_icon_name("view-grid-symbolic");
    m_ifs_button.set_tooltip_text("Maps -- the IFS's copies of the frame");
    m_ifs_button.set_popover(m_ifs_panel);
    m_ifs_button.set_visible(false);
    header->pack_start(m_ifs_button);
    m_decode_button.set_icon_name("view-dual-symbolic");
    m_decode_button.set_tooltip_text("Fractal decode -- detail and steps");
    m_decode_button.set_popover(m_decode_panel);
    m_decode_button.set_visible(false);
    header->pack_start(m_decode_button);
    m_land_button.set_icon_name("weather-few-clouds-symbolic");
    m_land_button.set_tooltip_text("Landscape -- the land, the light and the camera");
    m_land_button.set_popover(m_land_panel);
    m_land_button.set_visible(false);
    header->pack_start(m_land_button);
    m_space_button.set_icon_name("weather-clear-night-symbolic");
    m_space_button.set_tooltip_text("Space -- the gas, the dust, the stars and their light");
    m_space_button.set_popover(m_space_panel);
    m_space_button.set_visible(false);
    header->pack_start(m_space_button);
    m_blend_button.set_icon_name("document-edit-symbolic");
    m_blend_button.set_tooltip_text("Blend -- the photo over the fractal, and where it gives way  (B paints)");
    m_blend_button.set_popover(m_blend_panel);
    m_blend_button.set_visible(false);
    header->pack_start(m_blend_button);
    m_flight_button.set_icon_name("airplane-mode-symbolic");
    m_flight_button.set_tooltip_text("Flight -- fly a track around the fractal  (Space)");
    m_flight_button.set_popover(m_flight_panel);
    header->pack_start(m_flight_button);
    {
        m_iterations.set_range(core::kMinIter, core::kMaxIter);
        m_iterations.set_increments(64, 512);
        m_iterations.set_digits(0);
        m_iterations.set_numeric(true);
        m_iterations.set_width_chars(5);
        m_iterations.set_tooltip_text("Iterations -- more shows finer detail deep in, and takes longer");
        m_iterations.signal_value_changed().connect(sigc::mem_fun(*this, &Shell::on_iterations));
        // s003: Auto -- iterations rise with the zoom. Typing a count (or the
        // +/-) fixes it and turns Auto off; pressing Auto hands it back.
        m_auto_iter.set_label("Auto");
        m_auto_iter.set_tooltip_text("Iterations rise as you zoom in. Set a number to fix it.");
        m_auto_iter.signal_toggled().connect(sigc::mem_fun(*this, &Shell::on_auto_iterations));
        auto iter_box = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL);
        iter_box->add_css_class("linked");
        iter_box->append(m_iterations);
        iter_box->append(m_auto_iter);
        header->pack_start(*iter_box);
    }

    m_menu_button.set_icon_name("open-menu-symbolic");
    m_menu_button.set_menu_model(build_menu());
    header->pack_end(m_menu_button);

    // Undo / Redo / Home -- buttons as well as keys: a first-time user sees
    // that every move can be taken back.
    m_redo_button.set_icon_name("edit-redo-symbolic");
    m_redo_button.set_action_name("win.redo");
    header->pack_end(m_redo_button);
    m_undo_button.set_icon_name("edit-undo-symbolic");
    m_undo_button.set_action_name("win.undo");
    header->pack_end(m_undo_button);
    m_home_button.set_icon_name("go-home-symbolic");
    m_home_button.set_tooltip_text("Home -- this family's opening view  (Ctrl+0)");
    m_home_button.set_action_name("win.home");
    header->pack_end(m_home_button);

    set_titlebar(*header);
}

// ─────────────────────────────────────────────────────────────────────────────
// The edge drawers, floated over the canvas. Left teaches (how to explore),
// right reports (the exact view, the last render). Only one opens at a time;
// core::Drawers owns that rule and apply_drawers paints it.
// ─────────────────────────────────────────────────────────────────────────────
void Shell::build_drawers() {  // zone: overlay + two edge drawers, tabs, scrim
    m_left_panel.add_css_class("background");
    m_left_panel.add_css_class("drawer-panel");
    m_left_panel.add_css_class("left");
    m_left_panel.set_size_request(360, -1);
    {
        auto title = Gtk::make_managed<Gtk::Label>("Exploring");
        title->set_xalign(0.0f);
        title->add_css_class("title-4");
        auto body = Gtk::make_managed<Gtk::Label>();
        body->set_wrap(true);
        body->set_xalign(0.0f);
        body->set_yalign(0.0f);
        body->set_markup(
            "<b>Drag</b> to pan. <b>Scroll</b> to zoom where the pointer is. "
            "<b>Shift+drag</b> a box to zoom into it; <b>Ctrl+drag</b> a box to "
            "zoom out so the whole view shrinks into it.\n\n"
            "<b>Right-click</b> the Mandelbrot to open the <i>Julia set</i> for that "
            "point -- every point of the Mandelbrot has one, and points near its edge "
            "make the richest.\n\n"
            "Iterations rise by themselves as you zoom (<b>Auto</b>); type a "
            "number to fix them.\n\n"
            "<b>Photo</b> (the picture button, or drop one on the window): orbits "
            "that land in it take its colours, so it repeats through every "
            "spiral. Zoom into one and press <b>Trap here</b>.\n\n"
            "<b>IFS</b> (the last family): copies of a picture made of copies. "
            "The grid button holds the maps; <b>E</b> edits the collage over the "
            "photo (drag a copy, a corner, the round handle); <b>Auto-fit</b> "
            "covers the photo's subject for you.\n\n"
            "<b>Fractal decode</b>: the photo rewritten as rules and drawn back "
            "from grey. Zoom in past its pixels and the rules invent the detail. "
            "Its button holds <b>Detail</b> and <b>Steps</b>.\n\n"
            "<b>Blend</b> (the brush button): lay the photo over the fractal and "
            "say where the fractal shows through -- around the subject, "
            "everywhere, or nowhere -- then <b>B</b> and paint: <b>X</b> swaps "
            "fractal / photo, <b>[</b> <b>]</b> size the brush. A face keeps "
            "its likeness while the rest dissolves.\n\n"
            "<b>Ctrl+S</b> saves a <i>.benoit</i> folder (the view and a copy of "
            "the photo); <b>Ctrl+O</b> opens one.\n\n"
            "<b>Flight</b> (the plane button, or <b>Space</b>): the camera flies "
            "a track -- a random tour of the edge, zooming in, out and about, or "
            "keys you set by hand with <b>K</b>. Export it as a video.\n\n"
            "Every move is a step: <b>Ctrl+Z</b> walks back, <b>Ctrl+Shift+Z</b> "
            "forward. <b>Ctrl+0</b> goes home.\n\n"
            "Keys on the canvas: arrows pan, <b>+</b> / <b>−</b> zoom, "
            "<b>Home</b>.");
        // s006: the maths, for the family on screen (refresh_maths), under
        // the how-to; the whole column scrolls.
        auto maths_title = Gtk::make_managed<Gtk::Label>("The maths");
        maths_title->set_xalign(0.0f);
        maths_title->add_css_class("title-4");
        maths_title->set_margin_top(8);
        m_maths.set_wrap(true);
        m_maths.set_xalign(0.0f);
        m_maths.set_yalign(0.0f);
        m_maths.set_selectable(true);
        auto column = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::VERTICAL, 8);
        column->set_margin_end(6);
        column->append(*title);
        column->append(*body);
        column->append(*Gtk::make_managed<Gtk::Separator>(Gtk::Orientation::HORIZONTAL));
        column->append(*maths_title);
        column->append(m_maths);
        auto scroll = Gtk::make_managed<Gtk::ScrolledWindow>();
        scroll->set_policy(Gtk::PolicyType::NEVER, Gtk::PolicyType::AUTOMATIC);
        scroll->set_vexpand(true);
        scroll->set_child(*column);
        m_left_panel.append(*scroll);
    }
    m_left_drawer.set_child(m_left_panel);
    m_left_drawer.set_transition_type(Gtk::RevealerTransitionType::SLIDE_RIGHT);
    m_left_drawer.set_transition_duration(240);
    m_left_drawer.set_halign(Gtk::Align::START);
    m_left_drawer.set_valign(Gtk::Align::FILL);
    m_left_drawer.set_reveal_child(false);

    m_right_panel.add_css_class("background");
    m_right_panel.add_css_class("drawer-panel");
    m_right_panel.add_css_class("right");
    m_right_panel.set_size_request(300, -1);
    {
        auto title = Gtk::make_managed<Gtk::Label>("This view");
        title->set_xalign(0.0f);
        title->add_css_class("title-4");
        m_right_report.set_wrap(true);
        m_right_report.set_xalign(0.0f);
        m_right_report.set_yalign(0.0f);
        m_right_report.set_vexpand(true);
        m_right_report.set_selectable(true);   // copy a coordinate out
        m_right_panel.append(*title);
        m_right_panel.append(m_right_report);
    }
    m_right_drawer.set_child(m_right_panel);
    m_right_drawer.set_transition_type(Gtk::RevealerTransitionType::SLIDE_LEFT);
    m_right_drawer.set_transition_duration(240);
    m_right_drawer.set_halign(Gtk::Align::END);
    m_right_drawer.set_valign(Gtk::Align::FILL);
    m_right_drawer.set_reveal_child(false);

    m_scrim.add_css_class("drawer-scrim");
    m_scrim.set_hexpand(true);
    m_scrim.set_vexpand(true);
    m_scrim.set_visible(false);
    {
        auto click = Gtk::GestureClick::create();
        click->signal_released().connect([this](int, double, double) { on_close_drawers(); });
        m_scrim.add_controller(click);
    }

    m_left_tab.set_label("›");    // ›
    m_left_tab.add_css_class("drawer-tab");
    m_left_tab.set_halign(Gtk::Align::START);
    m_left_tab.set_valign(Gtk::Align::CENTER);
    m_left_tab.set_tooltip_text("How to explore (F9)");
    m_left_tab.set_action_name("win.toggle-left-drawer");

    m_right_tab.set_label("‹");   // ‹
    m_right_tab.add_css_class("drawer-tab-right");
    m_right_tab.set_halign(Gtk::Align::END);
    m_right_tab.set_valign(Gtk::Align::CENTER);
    m_right_tab.set_tooltip_text("This view (Shift+F9)");
    m_right_tab.set_action_name("win.toggle-right-drawer");

    m_overlay.add_overlay(m_scrim);
    m_overlay.add_overlay(m_left_tab);
    m_overlay.add_overlay(m_right_tab);
    m_overlay.add_overlay(m_left_drawer);
    m_overlay.add_overlay(m_right_drawer);
}

Glib::RefPtr<Gio::Menu> Shell::build_menu() {  // zone: hamburger model
    auto menu = Gio::Menu::create();

    // Undo / Redo, re-labelled live ("Undo Zoom in") and greyed when there is
    // nothing to do -- update_undo_ui() owns this section.
    m_edit_menu = Gio::Menu::create();
    m_edit_menu->append("Undo", "win.undo");
    m_edit_menu->append("Redo", "win.redo");
    menu->append_section(m_edit_menu);

    // s005: saved work. Open Recent lists bundles (rebuild_recent_menu).
    auto file = Gio::Menu::create();
    file->append("New", "win.new");
    file->append("Open…", "win.open");
    m_recent_menu = Gio::Menu::create();
    file->append_submenu("Open Recent", m_recent_menu);
    file->append("Save", "win.save");
    file->append("Save As…", "win.save-as");
    file->append("Export…", "win.export");
    file->append("Open Photo…", "win.open-photo");
    menu->append_section(file);

    auto view = Gio::Menu::create();
    view->append("Home", "win.home");
    view->append("Draw with the GPU", "win.use-gpu");
    view->append("Julia preview", "win.julia-preview");
    view->append("How to explore", "win.toggle-left-drawer");
    view->append("This view", "win.toggle-right-drawer");
    menu->append_section(view);

    auto diag = Gio::Menu::create();
    diag->append("Dump registry", "win.dump-registry");
    menu->append_section(diag);

    auto app = Gio::Menu::create();
    app->append("Keyboard shortcuts", "win.shortcuts");
    app->append("About Benoit", "win.about");
    app->append("Quit", "win.quit");
    menu->append_section(app);
    return menu;
}

}  // namespace benoit
