#include "ExportDialog.hpp"
#include "Log.hpp"
#include "Registry.hpp"
#include "core/Export.hpp"

#include <giomm/file.h>
#include <gtkmm/filedialog.h>
#include <gtkmm/headerbar.h>
#include <gtkmm/label.h>
#include <gtkmm/stringlist.h>

#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>

namespace benoit {

namespace {
constexpr int kPresets[] = {1, 2, 4, 8};   // times the window; then "Custom"
std::string ext_of(const std::string& fmt) { return fmt == "jpeg" ? ".jpg" : fmt == "tiff" ? ".tiff" : ".png"; }
std::string label_of(const std::string& fmt) { return fmt == "jpeg" ? "JPEG" : fmt == "tiff" ? "TIFF" : "PNG"; }
std::string lower(std::string s) { for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; }

Gtk::Label* caption(const char* text) {
    auto l = Gtk::make_managed<Gtk::Label>(text);
    l->set_xalign(0.0f);
    l->set_width_chars(8);
    return l;
}
}  // namespace

ExportDialog::ExportDialog(Gtk::Window& parent)
    : m_parent(parent),
      m_page("shell.export.page", Gtk::Orientation::VERTICAL, 10),
      m_preset("shell.export.preset"),
      m_w("shell.export.w"), m_h("shell.export.h"),
      m_format("shell.export.format"),
      m_info("shell.export.info"),
      m_cancel("shell.export.cancel"), m_go("shell.export.go") {
    set_name("shell.export");
    registry::add("shell.export", this);
    set_title("Export");
    set_modal(true);
    set_resizable(false);
    set_transient_for(parent);
    set_hide_on_close(true);
    auto* hb = Gtk::make_managed<Gtk::HeaderBar>();
    hb->set_show_title_buttons(true);
    set_titlebar(*hb);

    m_page.set_margin(18);
    m_page.set_size_request(400, -1);

    // Size.
    auto sizes = Gtk::StringList::create({"The window", "2 x the window", "4 x the window", "8 x the window", "Custom"});
    m_preset.set_model(sizes);
    m_preset.property_selected().signal_changed().connect([this] {
        if (!m_syncing) set_size_preset(static_cast<int>(m_preset.get_selected()));
    });
    auto prow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    prow->append(*caption("Size"));
    m_preset.set_hexpand(true);
    prow->append(m_preset);
    m_page.append(*prow);

    auto srow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    srow->append(*caption(""));
    for (auto* s : {&m_w, &m_h}) {
        s->set_range(16, core::kMaxExportSide);
        s->set_increments(16, 256);
        s->set_digits(0);
        s->set_width_chars(6);
        s->set_numeric(true);
    }
    m_w.signal_value_changed().connect([this] { on_width(); });
    m_h.signal_value_changed().connect([this] { on_height(); });
    srow->append(m_w);
    srow->append(*Gtk::make_managed<Gtk::Label>("×"));
    srow->append(m_h);
    auto px = Gtk::make_managed<Gtk::Label>("px");
    px->add_css_class("dim-label");
    srow->append(*px);
    m_page.append(*srow);
    m_keep.set_label("Keep the window's shape");
    m_keep.set_active(true);
    m_keep.set_margin_start(8 + 8 * 8);
    m_keep.signal_toggled().connect([this] { on_width(); });
    m_page.append(m_keep);

    // Format: what GdkPixbuf can write here, in this order.
    for (const char* want : {"png", "tiff", "jpeg"})
        for (const auto& f : Gdk::Pixbuf::get_formats())
            if (f.get_name() == want && f.is_writable()) { m_formats.push_back(want); break; }
    if (m_formats.empty()) m_formats.push_back("png");
    std::vector<Glib::ustring> names;
    for (const auto& f : m_formats) names.push_back(label_of(f));
    m_format.set_model(Gtk::StringList::create(names));
    auto frow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    frow->append(*caption("Format"));
    m_format.set_hexpand(true);
    frow->append(m_format);
    m_page.append(*frow);

    m_info.set_xalign(0.0f);
    m_info.set_wrap(true);
    m_info.set_max_width_chars(48);
    m_info.add_css_class("dim-label");
    m_page.append(m_info);

    m_bar.set_show_text(true);
    m_bar.set_visible(false);
    m_page.append(m_bar);

    auto brow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    brow->set_halign(Gtk::Align::END);
    brow->set_margin_top(6);
    m_cancel.set_label("Close");
    m_go.set_label("Export…");
    m_go.add_css_class("suggested-action");
    m_cancel.signal_clicked().connect([this] {
        if (m_running) stop(); else set_visible(false);
    });
    m_go.signal_clicked().connect([this] { choose_file(); });
    brow->append(m_cancel);
    brow->append(m_go);
    m_page.append(*brow);
    set_child(m_page);

    m_tick.connect(sigc::mem_fun(*this, &ExportDialog::on_progress));
    m_finished.connect([this] {
        if (m_thread.joinable()) m_thread.join();
        std::string msg;
        { std::lock_guard lk(m_mx); msg = m_result; }
        running(false);
        if (m_on_done) m_on_done(msg);
        if (msg.rfind("Exported", 0) == 0) set_visible(false);
        else m_info.set_text(msg);
    });
    signal_close_request().connect([this] {
        if (m_running) stop();
        return false;
    }, false);
}

ExportDialog::~ExportDialog() {
    m_stop = true;
    if (m_thread.joinable()) m_thread.join();
    registry::remove(this);
}

void ExportDialog::open(ExportRequest r) {
    m_req = std::move(r);
    running(false);
    m_syncing = true;
    m_preset.set_selected(1);   // 2 x: a picture worth keeping, still quick
    m_syncing = false;
    set_size_preset(1);
    present();
}

void ExportDialog::set_size_preset(int k) {
    if (k < 0 || k >= static_cast<int>(std::size(kPresets))) return;   // Custom: leave the numbers
    m_syncing = true;
    m_w.set_value(m_req.win_w * kPresets[k]);
    m_h.set_value(m_req.win_h * kPresets[k]);
    m_syncing = false;
    update_info();
}

void ExportDialog::on_width() {
    if (m_syncing) return;
    m_syncing = true;
    if (m_keep.get_active())
        m_h.set_value(std::round(m_w.get_value() * m_req.win_h / std::max(m_req.win_w, 1)));
    m_preset.set_selected(static_cast<guint>(std::size(kPresets)));   // Custom
    m_syncing = false;
    update_info();
}

void ExportDialog::on_height() {
    if (m_syncing) return;
    m_syncing = true;
    if (m_keep.get_active())
        m_w.set_value(std::round(m_h.get_value() * m_req.win_w / std::max(m_req.win_h, 1)));
    m_preset.set_selected(static_cast<guint>(std::size(kPresets)));
    m_syncing = false;
    update_info();
}

void ExportDialog::update_info() {
    const int w = static_cast<int>(m_w.get_value()), h = static_cast<int>(m_h.get_value());
    const std::string no = core::export_refusal(m_req.view, w, h);
    m_go.set_sensitive(no.empty() && !m_running);
    if (!no.empty()) { m_info.set_text("Too big: " + no + "."); return; }
    const double mp = static_cast<double>(w) * h / 1e6;
    std::string s = std::format("{:.1f} megapixels, about {:.0f} MB in memory while it renders.", mp, mp * 3);
    if (m_req.view.blend.on && m_req.photo) s += " The blend is laid over it.";
    if (m_req.view.family == core::Family::Ifs) s += " The IFS is drawn in one piece.";
    m_info.set_text(s);
}

void ExportDialog::choose_file() {
    const std::string fmt = m_formats[std::min<std::size_t>(m_format.get_selected(), m_formats.size() - 1)];
    auto dialog = Gtk::FileDialog::create();
    dialog->set_title("Export the picture");
    dialog->set_modal(true);
    dialog->set_accept_label("Export");
    dialog->set_initial_name(m_req.name + ext_of(fmt));
    if (!m_req.folder.empty()) dialog->set_initial_folder(Gio::File::create_for_path(m_req.folder));
    dialog->save(*this, [this, dialog, fmt](const Glib::RefPtr<Gio::AsyncResult>& res) {
        try {
            auto f = dialog->save_finish(res);
            if (!f || f->get_path().empty()) return;
            std::string path = f->get_path();
            const std::string e = lower(std::filesystem::path(path).extension().string());
            const bool ok = fmt == "jpeg" ? (e == ".jpg" || e == ".jpeg")
                          : fmt == "tiff" ? (e == ".tif" || e == ".tiff") : e == ".png";
            if (!ok) path += ext_of(fmt);
            start(path);
        } catch (const Glib::Error& e) {
            if (auto lg = log::get(log::Area::Shell)) lg->info("export: {}", e.what());
        }
    });
}

void ExportDialog::running(bool on) {
    m_running = on;
    m_bar.set_visible(on);
    m_cancel.set_label(on ? "Cancel" : "Close");
    for (Gtk::Widget* w : {static_cast<Gtk::Widget*>(&m_preset), static_cast<Gtk::Widget*>(&m_w),
                           static_cast<Gtk::Widget*>(&m_h), static_cast<Gtk::Widget*>(&m_keep),
                           static_cast<Gtk::Widget*>(&m_format)})
        w->set_sensitive(!on);
    if (!on) update_info();
    else m_go.set_sensitive(false);
}

void ExportDialog::start(const std::string& path) {
    if (m_running) return;
    const int w = static_cast<int>(m_w.get_value()), h = static_cast<int>(m_h.get_value());
    const std::string fmt = m_formats[std::min<std::size_t>(m_format.get_selected(), m_formats.size() - 1)];
    Glib::RefPtr<Gdk::Pixbuf> pix;
    try {
        pix = Gdk::Pixbuf::create(Gdk::Colorspace::RGB, false, 8, w, h);
    } catch (...) {}
    if (!pix) { m_info.set_text("Not enough memory for a picture that big."); return; }
    m_stop = false;
    m_progress = 0;
    m_writing = false;
    running(true);
    m_bar.set_fraction(0);
    m_bar.set_text("Rendering…");
    m_info.set_text(std::format("{} × {} to {}", w, h, std::filesystem::path(path).filename().string()));
    if (m_thread.joinable()) m_thread.join();
    m_thread = std::jthread([this, pix, path, fmt, w, h, req = m_req] {
        const auto t0 = std::chrono::steady_clock::now();
        core::ExportOptions eo;
        eo.w = w; eo.h = h;
        eo.cancel = &m_stop;
        eo.photo = req.photo.get();
        eo.mask = req.mask.empty() ? nullptr : &req.mask;
        eo.progress = [this](double p) { m_progress = p; m_tick.emit(); };
        guint8* px = pix->get_pixels();
        const int stride = pix->get_rowstride();
        const bool ok = core::export_tiles(req.view, eo, [&](int x0, int y0, const core::Image& p) {
            for (int y = 0; y < p.h; ++y) {
                guint8* row = px + static_cast<std::ptrdiff_t>(y0 + y) * stride + 3 * x0;
                const std::uint32_t* src = p.px.data() + static_cast<std::ptrdiff_t>(y) * p.w;
                for (int x = 0; x < p.w; ++x) {
                    row[3 * x]     = static_cast<guint8>(src[x] >> 16);
                    row[3 * x + 1] = static_cast<guint8>(src[x] >> 8);
                    row[3 * x + 2] = static_cast<guint8>(src[x]);
                }
            }
        });
        std::string msg;
        const std::string name = std::filesystem::path(path).filename().string();
        if (!ok) {
            msg = m_stop ? "Export cancelled." : "The export could not be rendered.";
        } else {
            m_writing = true;
            m_tick.emit();
            try {
                if (fmt == "jpeg") pix->save(path, fmt, {"quality"}, {"95"});
                else               pix->save(path, fmt);
                const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
                msg = std::format("Exported {} ({} × {}, {:.1f} s)", name, w, h, s);
            } catch (const Glib::Error& e) {
                msg = "Could not write " + name + ": " + e.what();
            }
        }
        { std::lock_guard lk(m_mx); m_result = msg; }
        m_finished.emit();
    });
}

void ExportDialog::stop() {
    m_stop = true;
    m_bar.set_text("Cancelling…");
}

void ExportDialog::on_progress() {
    if (!m_running) return;
    if (m_writing) { m_bar.set_fraction(1.0); m_bar.set_text("Writing the file…"); return; }
    if (m_stop) return;
    const double p = m_progress.load();
    m_bar.set_fraction(p);
    m_bar.set_text(m_req.view.family == core::Family::Ifs && p < 1.0 ? "Rendering (in one piece)…"
                                                                      : std::format("Rendering… {:.0f}%", 100 * p));
}

}  // namespace benoit
