#include "ExportDialog.hpp"
#include "Log.hpp"
#include "Registry.hpp"
#include "core/Export.hpp"

#include "core/Flight.hpp"

#include <giomm/file.h>
#include <glibmm/miscutils.h>
#include <glibmm/spawn.h>
#include <gtkmm/filedialog.h>
#include <gtkmm/headerbar.h>
#include <gtkmm/label.h>
#include <gtkmm/stringlist.h>

#include <chrono>
#include <cstdio>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>

namespace benoit {

namespace {
// A size preset: a fixed size (w x h), or `times` the window. Then "Custom".
struct Preset { const char* name; int w, h, times; };
constexpr Preset kPicturePresets[] = {
    {"The window", 0, 0, 1}, {"2 x the window", 0, 0, 2}, {"4 x the window", 0, 0, 4}, {"8 x the window", 0, 0, 8}};
// s012: video sizes are 16:9.
constexpr Preset kFlightPresets[] = {
    {"720p HD (1280 × 720)", 1280, 720, 0}, {"1080p Full HD (1920 × 1080)", 1920, 1080, 0},
    {"4K UHD (3840 × 2160)", 3840, 2160, 0}, {"The window", 0, 0, 1}};
std::string ext_of(const std::string& fmt) { return fmt == "jpeg" ? ".jpg" : fmt == "tiff" ? ".tiff" : ".png"; }
std::string label_of(const std::string& fmt) { return fmt == "jpeg" ? "JPEG" : fmt == "tiff" ? "TIFF" : "PNG"; }
std::string video_ext(const std::string& enc) { return enc == "libvpx-vp9" ? ".webm" : ".mp4"; }
std::string shell_quote(const std::string& s) {
    std::string q = "'";
    for (char c : s) { if (c == '\'') q += "'\\''"; else q += c; }
    return q + "'";
}
constexpr int kFps[] = {24, 30, 60};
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
      m_fps("shell.export.fps"),
      m_smooth("shell.export.smooth"),
      m_quality("shell.export.quality"),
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
    m_keep.set_label("Keep the shape");
    m_keep.set_active(true);
    m_keep.set_margin_start(8 + 8 * 8);
    m_keep.signal_toggled().connect([this] { on_width(); });
    m_page.append(m_keep);

    // Format: what GdkPixbuf can write here, in this order.
    for (const char* want : {"png", "tiff", "jpeg"})
        for (const auto& f : Gdk::Pixbuf::get_formats())
            if (f.get_name() == want && f.is_writable()) { m_formats.push_back(want); break; }
    if (m_formats.empty()) m_formats.push_back("png");

    auto frow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    frow->append(*caption("Format"));
    m_format.set_hexpand(true);
    frow->append(m_format);
    m_page.append(*frow);
    m_format.property_selected().signal_changed().connect([this] {
        if (m_quality_row) m_quality_row->set_visible(m_req.flight && format_key() == "video");
        if (!m_syncing) update_info();
    });

    // s010: frames a second, for a flight.
    m_fps.set_model(Gtk::StringList::create({"24 frames a second", "30 frames a second", "60 frames a second"}));
    m_fps.set_selected(1);
    m_fps.property_selected().signal_changed().connect([this] { if (!m_syncing) update_info(); });
    m_fps_row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    m_fps_row->append(*caption("Frames"));
    m_fps.set_hexpand(true);
    m_fps_row->append(m_fps);
    m_page.append(*m_fps_row);

    // s012: video quality -- the file's size.
    m_quality.set_model(Gtk::StringList::create({"Small file", "Balanced", "High quality"}));
    m_quality.set_selected(1);
    m_quality.property_selected().signal_changed().connect([this] { if (!m_syncing) update_info(); });
    m_quality_row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    m_quality_row->append(*caption("Quality"));
    m_quality.set_hexpand(true);
    m_quality_row->append(m_quality);
    m_page.append(*m_quality_row);

    // s011: samples per pixel. One sample per pixel makes thin filaments
    // grainy, and in a movie the grain crawls from frame to frame.
    m_smooth.set_model(Gtk::StringList::create({"Off (1 sample)", "2 × 2 samples", "3 × 3 samples", "4 × 4 samples"}));
    m_smooth.set_selected(2);
    m_smooth.property_selected().signal_changed().connect([this] { if (!m_syncing) update_info(); });
    auto smrow = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL, 8);
    smrow->append(*caption("Smoothing"));
    m_smooth.set_hexpand(true);
    smrow->append(m_smooth);
    m_page.append(*smrow);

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
    if (m_req.flight) find_encoder();
    m_shown_formats.clear();
    std::vector<Glib::ustring> names;
    if (m_req.flight) {
        if (!m_encoder.empty()) {
            m_shown_formats.push_back("video");
            names.push_back(m_encoder == "libvpx-vp9" ? "WebM video" : "MP4 video");
        }
        m_shown_formats.push_back("frames");
        names.push_back("PNG frames (a folder)");
    } else {
        for (const auto& f : m_formats) { m_shown_formats.push_back(f); names.push_back(label_of(f)); }
    }
    set_title(m_req.flight ? "Export the flight" : "Export");
    m_fps_row->set_visible(m_req.flight);
    m_quality_row->set_visible(m_req.flight && !m_encoder.empty());
    running(false);
    m_syncing = true;
    m_format.set_model(Gtk::StringList::create(names));
    m_format.set_selected(0);
    {
        std::vector<Glib::ustring> sizes;
        for (const auto& p : presets()) sizes.push_back(p.name);
        sizes.push_back("Custom");
        m_preset.set_model(Gtk::StringList::create(sizes));
    }
    // A picture: 2 x (worth keeping, still quick). A flight: 1080p, 16:9 (s012).
    const int first = 1;
    m_preset.set_selected(first);
    // s011: a flight wants 3 x 3 (the shimmer goes); a picture 2 x 2.
    m_smooth.set_selected(m_req.flight ? 2 : 1);
    m_syncing = false;
    set_size_preset(first);
    present();
}

std::string ExportDialog::format_key() const {
    if (m_shown_formats.empty()) return "png";
    return m_shown_formats[std::min<std::size_t>(m_format.get_selected(), m_shown_formats.size() - 1)];
}

// ffmpeg, if this system has it, and the best encoder it offers.
void ExportDialog::find_encoder() {
    if (m_encoder_checked) return;
    m_encoder_checked = true;
    m_ffmpeg = Glib::find_program_in_path("ffmpeg");
    if (m_ffmpeg.empty()) return;
    std::string out, err;
    int status = 0;
    try {
        Glib::spawn_sync("", std::vector<std::string>{m_ffmpeg, "-hide_banner", "-encoders"}, Glib::SpawnFlags::DEFAULT,
                         {}, &out, &err, &status);
    } catch (const Glib::Error&) { return; }
    for (const char* e : {"libx264", "libopenh264", "libvpx-vp9", "mpeg4"})
        if (out.find(std::string(" ") + e + " ") != std::string::npos) { m_encoder = e; break; }
}

std::span<const ExportDialog::PresetRef> ExportDialog::presets() const {
    static const auto pic = [] { std::vector<PresetRef> v; for (auto& p : kPicturePresets) v.push_back({p.name, p.w, p.h, p.times}); return v; }();
    static const auto fly = [] { std::vector<PresetRef> v; for (auto& p : kFlightPresets) v.push_back({p.name, p.w, p.h, p.times}); return v; }();
    return m_req.flight ? std::span<const PresetRef>(fly) : std::span<const PresetRef>(pic);
}

void ExportDialog::set_size_preset(int k) {
    const auto ps = presets();
    if (k < 0 || k >= static_cast<int>(ps.size())) return;   // Custom: leave the numbers
    const auto& p = ps[static_cast<std::size_t>(k)];
    const int w = p.times ? m_req.win_w * p.times : p.w, h = p.times ? m_req.win_h * p.times : p.h;
    m_aspect = static_cast<double>(w) / std::max(h, 1);   // "Keep the shape" keeps this one
    m_syncing = true;
    m_w.set_value(w);
    m_h.set_value(h);
    m_syncing = false;
    update_info();
}

void ExportDialog::on_width() {
    if (m_syncing) return;
    m_syncing = true;
    if (m_keep.get_active())
        m_h.set_value(std::round(m_w.get_value() / m_aspect));
    m_preset.set_selected(static_cast<guint>(presets().size()));   // Custom
    m_syncing = false;
    update_info();
}

void ExportDialog::on_height() {
    if (m_syncing) return;
    m_syncing = true;
    if (m_keep.get_active())
        m_w.set_value(std::round(m_h.get_value() * m_aspect));
    m_preset.set_selected(static_cast<guint>(presets().size()));
    m_syncing = false;
    update_info();
}

core::VideoQuality ExportDialog::quality() const {
    return static_cast<core::VideoQuality>(std::min<guint>(m_quality.get_selected(), 2));
}

int ExportDialog::supersample() const {
    return 1 + static_cast<int>(std::min<guint>(m_smooth.get_selected(), core::kMaxSupersample - 1));
}

void ExportDialog::update_info() {
    const int w = static_cast<int>(m_w.get_value()), h = static_cast<int>(m_h.get_value());
    const int ss = supersample();
    const std::string no = core::export_refusal(m_req.view, w, h, ss);
    const std::string cost = ss > 1 ? std::format(" Smoothing renders {} samples a pixel ({}× the work).", ss * ss, ss * ss)
                                    : std::string(" No smoothing: fine detail may shimmer.");
    m_go.set_sensitive(no.empty() && !m_running);
    if (!no.empty()) { m_info.set_text("Too big: " + no + "."); return; }
    if (m_req.flight) {
        const int fps = kFps[std::min<guint>(m_fps.get_selected(), 2)];
        const double T = core::track_seconds(m_req.view);
        const int n = std::max(1, static_cast<int>(std::ceil(T * fps)));
        std::string s = std::format("{} frames ({:.0f} s at {} a second), {:.1f} megapixels each.", n, T, fps,
                                    static_cast<double>(w) * h / 1e6);
        if (format_key() == "video") {
            if (core::is_h264(m_encoder))
                s += std::format(" H.264 by ffmpeg ({}), roughly {:.0f} MB.", m_encoder,
                                 core::video_megabytes(m_encoder, w, h, fps, T, quality()));
            else
                s += " Encoded by ffmpeg (" + m_encoder + ") -- not H.264: this ffmpeg has no H.264 encoder "
                     "(libx264 or libopenh264), so the file is bigger.";
        }
        else if (m_encoder.empty()) s += " No video: ffmpeg was not found, so the frames go in a folder.";
        if (m_req.view.blend.on && m_req.photo) s += " The blend is laid over each.";
        s += cost;
        if (m_req.view.auto_iter) s += " Iterations are held steady for the whole flight.";
        m_info.set_text(s);
        return;
    }
    const double mp = static_cast<double>(w) * h / 1e6;
    std::string s = std::format("{:.1f} megapixels, about {:.0f} MB in memory while it renders.", mp, mp * 3);
    if (m_req.view.blend.on && m_req.photo) s += " The blend is laid over it.";
    if (m_req.view.family == core::Family::Ifs) s += " The IFS is drawn in one piece.";
    s += cost;
    m_info.set_text(s);
}

void ExportDialog::choose_file() {
    const std::string fmt = format_key();
    auto dialog = Gtk::FileDialog::create();
    dialog->set_title(m_req.flight ? "Export the flight" : "Export the picture");
    dialog->set_modal(true);
    dialog->set_accept_label("Export");
    if (fmt == "video")       dialog->set_initial_name(m_req.name + " flight" + video_ext(m_encoder));
    else if (fmt == "frames") dialog->set_initial_name(m_req.name + " flight frames");
    else                      dialog->set_initial_name(m_req.name + ext_of(fmt));
    if (!m_req.folder.empty()) dialog->set_initial_folder(Gio::File::create_for_path(m_req.folder));
    dialog->save(*this, [this, dialog, fmt](const Glib::RefPtr<Gio::AsyncResult>& res) {
        try {
            auto f = dialog->save_finish(res);
            if (!f || f->get_path().empty()) return;
            std::string path = f->get_path();
            if (fmt == "video" || fmt == "frames") {
                if (fmt == "video" && lower(std::filesystem::path(path).extension().string()) != video_ext(m_encoder))
                    path += video_ext(m_encoder);
                start_flight(path);
                return;
            }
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
                           static_cast<Gtk::Widget*>(&m_format), static_cast<Gtk::Widget*>(&m_fps),
                           static_cast<Gtk::Widget*>(&m_smooth),
                           static_cast<Gtk::Widget*>(&m_quality)})
        w->set_sensitive(!on);
    if (!on) update_info();
    else m_go.set_sensitive(false);
}

void ExportDialog::start(const std::string& path) {
    if (m_running) return;
    const int w = static_cast<int>(m_w.get_value()), h = static_cast<int>(m_h.get_value());
    const std::string fmt = format_key();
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
    m_thread = std::jthread([this, pix, path, fmt, w, h, ss = supersample(), req = m_req] {
        const auto t0 = std::chrono::steady_clock::now();
        core::ExportOptions eo;
        eo.w = w; eo.h = h;
        eo.supersample = ss;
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
    if (m_req.flight) {
        const int n = m_frames_total.load();
        m_bar.set_text(std::format("Frame {} of {}", std::min(n, static_cast<int>(std::lround(p * n)) + 1), n));
        return;
    }
    m_bar.set_text(m_req.view.family == core::Family::Ifs && p < 1.0 ? "Rendering (in one piece)…"
                                                                      : std::format("Rendering… {:.0f}%", 100 * p));
}

// s010: the flight, frame by frame through export_image, into ffmpeg's
// stdin (raw RGB) or into numbered PNGs in a folder.
void ExportDialog::start_flight(const std::string& path) {
    if (m_running) return;
    int w = static_cast<int>(m_w.get_value()), h = static_cast<int>(m_h.get_value());
    const bool video = format_key() == "video";
    if (video) { w -= w % 2; h -= h % 2; }   // 4:2:0 video wants even sides
    const int fps = kFps[std::min<guint>(m_fps.get_selected(), 2)];
    const double T = core::track_seconds(m_req.view);
    const int n = std::max(1, static_cast<int>(std::ceil(T * fps)));
    if (!video) {
        std::error_code ec;
        std::filesystem::create_directories(path, ec);
        if (ec) { m_info.set_text("Could not make the folder: " + ec.message()); return; }
    }
    m_stop = false;
    m_progress = 0;
    m_writing = false;
    m_frames_total = n;
    running(true);
    m_bar.set_fraction(0);
    m_info.set_text(std::format("{} frames, {} × {}, to {}", n, w, h, std::filesystem::path(path).filename().string()));
    if (m_thread.joinable()) m_thread.join();
    m_thread = std::jthread([this, path, video, w, h, fps, n, ss = supersample(), q = quality(), req = m_req, ffmpeg = m_ffmpeg, enc = m_encoder] {
        const auto t0 = std::chrono::steady_clock::now();
        const std::string name = std::filesystem::path(path).filename().string();
        std::string msg;
        FILE* pipe = nullptr;
        if (video) {
            std::string cmd = shell_quote(ffmpeg) + " -y -loglevel error -f rawvideo -pix_fmt rgb24 -s " +
                              std::to_string(w) + "x" + std::to_string(h) + " -r " + std::to_string(fps) + " -i -";
            for (const auto& a : core::video_encode_args(enc, w, h, fps, q)) cmd += " " + shell_quote(a);
            cmd += " " + shell_quote(path);
            pipe = popen(cmd.c_str(), "w");
            if (!pipe) msg = "Could not start ffmpeg.";
        }
        std::vector<guint8> rgb(static_cast<std::size_t>(w) * h * 3);
        bool ok = msg.empty();
        // s011: one iteration count for every frame, so detail does not pop.
        const core::View steady = core::flight_steady(req.view);
        for (int i = 0; ok && i < n; ++i) {
            if (m_stop) { ok = false; break; }
            const core::View fv = core::track_view(steady, static_cast<double>(i) / fps, req.photo.get());
            core::ExportOptions eo;
            eo.w = w; eo.h = h;
            eo.supersample = ss;
            eo.cancel = &m_stop;
            eo.photo = req.photo.get();
            eo.mask = req.mask.empty() ? nullptr : &req.mask;
            core::Image img;
            if (!core::export_image(fv, eo, img)) { ok = false; break; }
            for (std::size_t k = 0; k < img.px.size(); ++k) {
                rgb[3 * k]     = static_cast<guint8>(img.px[k] >> 16);
                rgb[3 * k + 1] = static_cast<guint8>(img.px[k] >> 8);
                rgb[3 * k + 2] = static_cast<guint8>(img.px[k]);
            }
            if (video) {
                if (std::fwrite(rgb.data(), 1, rgb.size(), pipe) != rgb.size()) { msg = "ffmpeg stopped taking frames."; ok = false; break; }
            } else {
                try {
                    auto pix = Gdk::Pixbuf::create_from_data(rgb.data(), Gdk::Colorspace::RGB, false, 8, w, h, w * 3);
                    pix->save((std::filesystem::path(path) / std::format("frame_{:05}.png", i + 1)).string(), "png");
                } catch (const Glib::Error& e) { msg = std::string("Could not write a frame: ") + e.what(); ok = false; break; }
            }
            m_progress = static_cast<double>(i + 1) / n;
            m_tick.emit();
        }
        if (pipe) {
            const int rc = pclose(pipe);
            if (ok && rc != 0) { msg = "ffmpeg could not make the video (exit " + std::to_string(rc) + ")."; ok = false; }
            if (!ok) { std::error_code ec; std::filesystem::remove(path, ec); }   // no half video left behind
        }
        if (ok) {
            const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            msg = std::format("Exported {} ({} frames, {} × {}, {:.1f} s)", name, n, w, h, s);
        } else if (msg.empty()) {
            msg = m_stop ? "Export cancelled." : "The flight could not be rendered.";
        }
        { std::lock_guard lk(m_mx); m_result = msg; }
        m_finished.emit();
    });
}

}  // namespace benoit
