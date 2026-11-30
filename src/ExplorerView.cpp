#include "ExplorerView.hpp"
#include "Log.hpp"
#include "Registry.hpp"

#include <gtkmm/eventcontrollerkey.h>
#include <gtkmm/eventcontrollermotion.h>
#include <gtkmm/eventcontrollerscroll.h>
#include <gtkmm/gestureclick.h>
#include <gtkmm/gesturedrag.h>
#include <gdk/gdkkeysyms.h>

#include <chrono>
#include <cmath>

namespace benoit {

namespace {
constexpr int    kPreviewStep = 4;
constexpr double kWheelStep   = 1.25;   // zoom per wheel notch
constexpr double kKeyZoom     = 1.5;    // zoom per + / - press
constexpr double kKeyPan      = 0.10;   // pan per arrow press, fraction of the width
}  // namespace

ExplorerView::ExplorerView(core::Document& doc, core::DocJournal& journal)
    : m_doc(doc), m_journal(journal) {
    set_name("shell.explorer");
    registry::add("shell.explorer", this);
    set_hexpand(true);
    set_vexpand(true);
    set_focusable(true);
    set_can_focus(true);
    set_draw_func(sigc::mem_fun(*this, &ExplorerView::draw));
    signal_resize().connect([this](int, int) { if (m_cpu) request(); });
    m_dispatch.connect(sigc::mem_fun(*this, &ExplorerView::on_done));
    build_input();
    m_thread = std::jthread([this](std::stop_token st) { worker_loop(st); });
}

ExplorerView::~ExplorerView() {
    m_cancel = true;
    m_thread.request_stop();
    m_cv.notify_all();
    if (m_thread.joinable()) m_thread.join();
    registry::remove(this);
}

void ExplorerView::refresh() {
    if (m_sel >= static_cast<int>(m_doc.view().ifs.maps.size())) select_map(-1);
    queue_draw();             // the old image, moved to the new view, right now
    if (m_cpu) request();     // the real one, soon
}

void ExplorerView::set_cpu_active(bool on) {
    if (on == m_cpu) return;
    m_cpu = on;
    m_image.reset();          // whatever it was, it is not this view any more
    if (on) {
        request();
    } else {
        std::lock_guard lk(m_mx);
        m_job.reset();
        m_cancel = true;      // stop the CPU; the GPU has it
    }
    queue_draw();
}

// ── drawing ────────────────────────────────────────────────────────────────
void ExplorerView::draw(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
    // Nothing of our own to show (the GPU is drawing, or the first CPU image
    // is not back yet): stay transparent -- what is underneath shows through
    // -- and draw only the box.
    if (!m_cpu || !m_image || m_image->w == 0) { draw_overlays(cr, w, h); return; }

    // Behind the stand-in: black (not transparent -- under us the GPU view
    // may still hold a stale frame from before the hand-over).
    cr->set_source_rgb(0, 0, 0);
    cr->paint();

    // The image was rendered for m_image_view at its own size (device px).
    // Map it to where the CURRENT view puts it: the plane point at the image's
    // top-left lands at to_pixel(now), and its pixels scale by span ratio.
    const core::View now = m_doc.view();
    const int sf = std::max(get_scale_factor(), 1);
    const double iw = m_image->w, ih = m_image->h;
    const core::Pt tl = core::to_plane(m_image_view, 0, 0, static_cast<int>(iw), static_cast<int>(ih));
    const core::Pt at = core::to_pixel(now, tl.x, tl.y, w, h);
    // Device px of the old image -> logical px of the canvas now.
    const double s = (m_image_view.span / ih) / (now.span / h);

    // s003 fix (Scott, s002 on Fedora: "GskCairoNode: out of memory"). A fast
    // wheel burst or a box zoom can move the view thousands of times between
    // two renders; the stale image then scales by x7500 (or 1/7500) and lands
    // tens of thousands of pixels away. Painted whole, pixman's fixed-point
    // coordinates overflow and cairo gives up with NO_MEMORY, which GSK
    // reports and draws nothing. So: show the stand-in only while it is
    // still a plausible stand-in -- same picture (family, Julia c), a sane
    // scale -- and paint only the part of it that is on the canvas.
    const bool same_picture = now.family == m_image_view.family &&
                              now.jr == m_image_view.jr && now.ji == m_image_view.ji;
    const double x0 = std::max(0.0, at.x), y0 = std::max(0.0, at.y);
    const double x1 = std::min<double>(w, at.x + iw * s), y1 = std::min<double>(h, at.y + ih * s);
    if (!same_picture || !(s > 1.0 / 64 && s < 64) || x1 <= x0 || y1 <= y0) {
        draw_overlays(cr, w, h);   // black until the preview pass lands (a few ms)
        return;
    }

    auto surf = Cairo::ImageSurface::create(
        reinterpret_cast<unsigned char*>(m_image->px.data()), Cairo::Surface::Format::RGB24,
        m_image->w, m_image->h, m_image->w * 4);
    cr->save();
    cr->rectangle(x0, y0, x1 - x0, y1 - y0);
    cr->clip();
    cr->translate(at.x, at.y);
    cr->scale(s, s);
    cr->set_source(surf, 0, 0);
    // Smooth only when the picture is stand-in (scaled); 1:1 stays crisp.
    const bool exact = std::fabs(s * sf - 1.0) < 1e-9;
    auto pat = cr->get_source();
    if (auto sp = std::dynamic_pointer_cast<Cairo::SurfacePattern>(pat))
        sp->set_filter(exact ? Cairo::SurfacePattern::Filter::NEAREST
                             : Cairo::SurfacePattern::Filter::GOOD);
    cr->paint();
    cr->restore();
    draw_overlays(cr, w, h);
}

// The box being dragged. In: a bright frame over a light veil -- this is what
// will fill the window. Out: a dashed frame -- the window will shrink into it.
void ExplorerView::draw_box(const Cairo::RefPtr<Cairo::Context>& cr) {
    if (m_drag != Drag::BoxIn && m_drag != Drag::BoxOut) return;
    const double x = std::min(m_bx0, m_bx1), y = std::min(m_by0, m_by1);
    const double w = std::fabs(m_bx1 - m_bx0), h = std::fabs(m_by1 - m_by0);
    if (w < 1 || h < 1) return;
    cr->save();
    cr->rectangle(x + 0.5, y + 0.5, w, h);
    if (m_drag == Drag::BoxIn) {
        cr->set_source_rgba(1, 1, 1, 0.12);
        cr->fill_preserve();
    } else {
        cr->set_dash(std::vector<double>{6.0, 4.0}, 0);
    }
    // Dark under light, so the frame reads over any palette.
    cr->set_line_width(3);
    cr->set_source_rgba(0, 0, 0, 0.6);
    cr->stroke_preserve();
    cr->set_line_width(1.25);
    cr->set_source_rgba(1, 1, 1, 0.95);
    cr->stroke();
    cr->restore();
}

void ExplorerView::draw_overlays(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
    if (collage_on()) draw_collage(cr, w, h);
    draw_box(cr);
}

bool ExplorerView::cancel_drag() {
    switch (m_drag) {
    case Drag::MapMove: case Drag::MapScale: case Drag::MapTurn:
        m_drag = Drag::None;
        core::doc::map_drag_cancel(m_journal);   // the copy goes back, no step
        return true;
    case Drag::Pan:
        m_drag = Drag::None;
        core::doc::pan_cancel(m_journal);   // the view goes back, no step
        return true;
    case Drag::BoxIn: case Drag::BoxOut:
        m_drag = Drag::None;
        queue_draw();
        return true;
    case Drag::None:
        return false;
    }
    return false;
}

// ── the worker ─────────────────────────────────────────────────────────────
void ExplorerView::request() {
    const int sf = std::max(get_scale_factor(), 1);
    const int w = get_width() * sf, h = get_height() * sf;
    if (w <= 0 || h <= 0) return;
    {
        std::lock_guard lk(m_mx);
        const core::View v = m_doc.view();
        m_job = Job{v, w, h, ++m_gen, nullptr};
        if ((v.trap.on || v.family == core::Family::Ifs || v.family == core::Family::Decode) && m_photo_source) m_job->photo = m_photo_source(v.trap.photo);
        m_cancel = true;   // whatever is in flight is stale now
    }
    m_cv.notify_one();
}

void ExplorerView::worker_loop(std::stop_token st) {
    using clock = std::chrono::steady_clock;
    while (!st.stop_requested()) {
        Job job;
        {
            std::unique_lock lk(m_mx);
            m_cv.wait(lk, st, [this] { return m_job.has_value(); });
            if (st.stop_requested()) return;
            job = *m_job;
            m_job.reset();
            m_cancel = false;
        }
        for (int step : {kPreviewStep, 1}) {
            const auto t0 = clock::now();
            core::Image img;
            core::RenderOptions opt;
            opt.step   = step;
            opt.cancel = &m_cancel;
            opt.photo  = job.photo.get();
            if (!core::render(job.view, job.w, job.h, img, opt)) break;   // superseded
            const double ms = std::chrono::duration<double, std::milli>(clock::now() - t0).count();
            {
                std::lock_guard lk(m_mx);
                m_done = Done{std::move(img), job.view, job.gen, step == 1, ms};
            }
            m_dispatch.emit();
        }
    }
}

void ExplorerView::on_done() {
    std::optional<Done> d;
    {
        std::lock_guard lk(m_mx);
        d.swap(m_done);
    }
    if (!d || !m_cpu) return;
    // An older generation than what is shown can arrive late; never step back.
    if (d->gen < m_shown_gen) return;
    m_shown_gen  = d->gen;
    m_image_view = d->view;
    m_image      = std::move(d->image);
    queue_draw();
    if (d->full) {
        if (auto lg = log::get(log::Area::Shell))
            lg->debug("render {}x{} in {:.1f} ms", m_image->w, m_image->h, d->ms);
        if (m_on_rendered) m_on_rendered(d->ms, m_image->w, m_image->h);
    }
}

// ── input: every write is a core::doc verb ────────────────────────────────
void ExplorerView::build_input() {
    // Primary-button drag. Plain = pan, ONE step from press to release.
    // Shift = box in, Ctrl = box out: the box is only drawn while dragging and
    // the zoom is ONE step at release (the view never changes mid-box).
    auto drag = Gtk::GestureDrag::create();
    drag->set_button(GDK_BUTTON_PRIMARY);
    drag->signal_drag_begin().connect([this, g = drag.get()](double x, double y) {
        grab_focus();
        const auto st = g->get_current_event_state();
        const bool shift = (st & Gdk::ModifierType::SHIFT_MASK) == Gdk::ModifierType::SHIFT_MASK;
        const bool ctrl  = (st & Gdk::ModifierType::CONTROL_MASK) == Gdk::ModifierType::CONTROL_MASK;
        if (!shift && !ctrl && collage_on()) {
            const Hit hit = hit_test(x, y);
            if (hit.kind != Drag::None) {
                select_map(hit.map);
                m_map0 = m_doc.view().ifs.maps[static_cast<std::size_t>(hit.map)];
                const core::Pt c = core::to_pixel(m_doc.view(), m_map0.e, m_map0.f, view_w(), view_h());
                m_cx0 = c.x; m_cy0 = c.y;
                m_px0 = x;   m_py0 = y;
                m_drag = hit.kind;
                core::doc::map_drag_begin(m_journal, hit.kind == Drag::MapMove  ? "Move map"
                                                   : hit.kind == Drag::MapScale ? "Scale map" : "Turn map");
                return;
            }
            select_map(-1);   // empty canvas: let go, and pan as usual
        }
        if (shift || ctrl) {
            m_drag = ctrl ? Drag::BoxOut : Drag::BoxIn;
            m_bx0 = m_bx1 = x;
            m_by0 = m_by1 = y;
            return;
        }
        m_drag = Drag::Pan;
        core::doc::pan_begin(m_journal, m_doc);
    });
    drag->signal_drag_update().connect([this](double dx, double dy) {
        switch (m_drag) {
        case Drag::Pan:
            core::doc::pan_to(m_journal, m_doc, dx, dy, view_w(), view_h());
            break;
        case Drag::BoxIn: case Drag::BoxOut:
            m_bx1 = m_bx0 + dx;
            m_by1 = m_by0 + dy;
            queue_draw();
            break;
        case Drag::MapMove: case Drag::MapScale: case Drag::MapTurn: {
            const core::View v = m_doc.view();
            if (m_sel < 0 || static_cast<std::size_t>(m_sel) >= v.ifs.maps.size()) break;
            const double k = v.span / view_h();   // plane units per logical px
            core::Map m = m_map0;
            if (m_drag == Drag::MapMove) {
                m = core::moved(m_map0, dx * k, -dy * k);
            } else {
                const double ax = m_px0 - m_cx0, ay = m_py0 - m_cy0;
                const double bx = m_px0 + dx - m_cx0, by = m_py0 + dy - m_cy0;
                if (m_drag == Drag::MapScale) {
                    const double r0 = std::hypot(ax, ay), r1 = std::hypot(bx, by);
                    if (r0 < 1 || r1 < 1) break;
                    m = core::scaled(m_map0, r1 / r0);
                } else {
                    // Screen y is down: a clockwise turn on screen is negative in the plane.
                    m = core::turned(m_map0, -(std::atan2(by, bx) - std::atan2(ay, ax)));
                }
            }
            core::doc::ifs_set_map(m_journal, m_doc, static_cast<std::size_t>(m_sel), m,
                                   m_drag == Drag::MapMove ? "Move map" : m_drag == Drag::MapScale ? "Scale map" : "Turn map");
            break;
        }
        case Drag::None:
            break;
        }
    });
    const auto finish = [this] {
        const Drag was = m_drag;
        m_drag = Drag::None;
        if (was == Drag::MapMove || was == Drag::MapScale || was == Drag::MapTurn) {
            core::doc::map_drag_end(m_journal);   // one step per drag of a copy
        } else if (was == Drag::Pan) {
            core::doc::pan_end(m_journal);   // whatever moved is kept, as one step
        } else if (was == Drag::BoxIn || was == Drag::BoxOut) {
            queue_draw();                    // the box goes away either way
            core::doc::zoom_to_box(m_journal, m_doc, m_bx0, m_by0, m_bx1, m_by1,
                                   view_w(), view_h(), was == Drag::BoxOut);
        }
    };
    drag->signal_drag_end().connect([finish](double, double) { finish(); });
    drag->signal_cancel().connect([finish](const Gdk::EventSequence*) { finish(); });
    add_controller(drag);

    // Right-click on the Mandelbrot: the Julia set for that point.
    auto click = Gtk::GestureClick::create();
    click->set_button(GDK_BUTTON_SECONDARY);
    click->signal_pressed().connect([this](int, double x, double y) {
        core::doc::julia_at(m_journal, m_doc, x, y, view_w(), view_h());
    });
    add_controller(click);

    // Wheel: zoom about the pointer. Notches inside 1.5 s merge into one step.
    auto scroll = Gtk::EventControllerScroll::create();
    scroll->set_flags(Gtk::EventControllerScroll::Flags::VERTICAL |
                      Gtk::EventControllerScroll::Flags::DISCRETE);
    scroll->signal_scroll().connect([this](double, double dy) {
        if (dy == 0) return false;
        const double x = m_px >= 0 ? m_px : 0.5 * view_w();
        const double y = m_py >= 0 ? m_py : 0.5 * view_h();
        core::doc::zoom_at(m_journal, m_doc, x, y, view_w(), view_h(), std::pow(kWheelStep, -dy));
        return true;
    }, false);
    add_controller(scroll);

    // Where the pointer is (for the wheel, and the coordinate readout).
    auto motion = Gtk::EventControllerMotion::create();
    motion->signal_motion().connect([this](double x, double y) {
        m_px = x; m_py = y;
        if (collage_on() && m_drag == Drag::None) {
            const Hit h = hit_test(x, y);
            set_cursor(h.kind == Drag::MapMove ? "move" : h.kind == Drag::MapScale ? "nwse-resize"
                     : h.kind == Drag::MapTurn ? "grab" : "default");
        }
        if (m_on_hover) m_on_hover(core::to_plane(m_doc.view(), x, y, view_w(), view_h()));
    });
    motion->signal_leave().connect([this] {
        m_px = m_py = -1;
        if (m_on_hover) m_on_hover(std::nullopt);
    });
    add_controller(motion);

    auto keys = Gtk::EventControllerKey::create();
    keys->signal_key_pressed().connect(
        [this](guint k, guint, Gdk::ModifierType st) { return on_key(k, st); }, false);
    add_controller(keys);
}

bool ExplorerView::on_key(guint keyval, Gdk::ModifierType state) {
    if (keyval == GDK_KEY_Escape && cancel_drag()) return true;
    const auto mods = state & (Gdk::ModifierType::CONTROL_MASK | Gdk::ModifierType::ALT_MASK);
    if (mods != Gdk::ModifierType{}) return false;   // chords belong to the window
    if (collage_on() && on_collage_key(keyval)) return true;
    if (keyval == GDK_KEY_e || keyval == GDK_KEY_E) {   // s006: the collage editor
        activate_action("win.edit-maps");
        return true;
    }
    const int w = view_w(), h = view_h();
    const double step = kKeyPan * w;
    switch (keyval) {
    case GDK_KEY_Left:  core::doc::pan_by(m_journal, m_doc,  step, 0, w, h); return true;
    case GDK_KEY_Right: core::doc::pan_by(m_journal, m_doc, -step, 0, w, h); return true;
    case GDK_KEY_Up:    core::doc::pan_by(m_journal, m_doc, 0,  step, w, h); return true;
    case GDK_KEY_Down:  core::doc::pan_by(m_journal, m_doc, 0, -step, w, h); return true;
    case GDK_KEY_plus: case GDK_KEY_equal: case GDK_KEY_KP_Add:
        core::doc::zoom_at(m_journal, m_doc, 0.5 * w, 0.5 * h, w, h, kKeyZoom); return true;
    case GDK_KEY_minus: case GDK_KEY_KP_Subtract:
        core::doc::zoom_at(m_journal, m_doc, 0.5 * w, 0.5 * h, w, h, 1.0 / kKeyZoom); return true;
    case GDK_KEY_Home:
        core::doc::home(m_journal, m_doc); return true;
    default:
        return false;
    }
}

// ── the collage editor (s006) ──────────────────────────────────────────────
bool ExplorerView::collage_on() const {
    return m_edit && m_doc.view().family == core::Family::Ifs;
}

void ExplorerView::set_editing(bool on) {
    if (on == m_edit) return;
    m_edit = on;
    if (!on) { select_map(-1); set_cursor("default"); }
    queue_draw();
}

void ExplorerView::select_map(int i) {
    const int n = static_cast<int>(m_doc.view().ifs.maps.size());
    if (i >= n) i = n - 1;
    if (i == m_sel) return;
    m_sel = i;
    queue_draw();
    if (m_on_selection) m_on_selection();
}

namespace {
constexpr double kHandle = 9.0;   // px: how near a handle counts
struct PxQuad { double x[4], y[4]; };
PxQuad px_quad(const core::View& v, const core::Map& m, int w, int h) {
    const core::Quad q = core::map_quad(m, v.ifs.frame_h);
    PxQuad r;
    for (int i = 0; i < 4; ++i) {
        const core::Pt p = core::to_pixel(v, q.x[i], q.y[i], w, h);
        r.x[i] = p.x; r.y[i] = p.y;
    }
    return r;
}
bool inside(const PxQuad& q, double x, double y) {
    // A parallelogram, maybe mirrored: inside if every edge has it on the same side.
    int pos = 0, neg = 0;
    for (int i = 0; i < 4; ++i) {
        const int j = (i + 1) % 4;
        const double c = (q.x[j] - q.x[i]) * (y - q.y[i]) - (q.y[j] - q.y[i]) * (x - q.x[i]);
        (c >= 0 ? pos : neg)++;
    }
    return pos == 4 || neg == 4;
}
// The turn handle: out from the middle of the copy's top edge, 26 px beyond.
core::Pt turn_handle(const PxQuad& q) {
    const double mx = 0.5 * (q.x[0] + q.x[1]), my = 0.5 * (q.y[0] + q.y[1]);
    const double cx = 0.25 * (q.x[0] + q.x[1] + q.x[2] + q.x[3]);
    const double cy = 0.25 * (q.y[0] + q.y[1] + q.y[2] + q.y[3]);
    double dx = mx - cx, dy = my - cy;
    const double len = std::max(std::hypot(dx, dy), 1e-9);
    dx /= len; dy /= len;
    return {mx + dx * 26, my + dy * 26};
}
}  // namespace

ExplorerView::Hit ExplorerView::hit_test(double x, double y) const {
    const core::View v = m_doc.view();
    const int w = view_w(), h = view_h();
    const int n = static_cast<int>(v.ifs.maps.size());
    if (m_sel >= 0 && m_sel < n) {
        const PxQuad q = px_quad(v, v.ifs.maps[static_cast<std::size_t>(m_sel)], w, h);
        const core::Pt t = turn_handle(q);
        if (std::hypot(x - t.x, y - t.y) <= kHandle) return {Drag::MapTurn, m_sel};
        for (int i = 0; i < 4; ++i)
            if (std::hypot(x - q.x[i], y - q.y[i]) <= kHandle) return {Drag::MapScale, m_sel};
        if (inside(q, x, y)) return {Drag::MapMove, m_sel};   // the selected one wins
    }
    for (int i = n - 1; i >= 0; --i)
        if (inside(px_quad(v, v.ifs.maps[static_cast<std::size_t>(i)], w, h), x, y)) return {Drag::MapMove, i};
    return {};
}

void ExplorerView::draw_collage(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
    const core::View v = m_doc.view();
    const double fh = v.ifs.frame_h;
    const core::Pt tl = core::to_pixel(v, -0.5, 0.5 * fh, w, h);
    const core::Pt br = core::to_pixel(v, 0.5, -0.5 * fh, w, h);
    cr->save();

    // The target, faintly: the photo in its frame, so the copies can be laid
    // over the subject (the collage theorem's whole game).
    m_edit_photo = m_photo_source && !v.trap.photo.empty() ? m_photo_source(v.trap.photo) : nullptr;
    if (m_edit_photo && !m_edit_photo->empty() && br.x - tl.x > 1 && br.y - tl.y > 1 &&
        br.x - tl.x < 40000 && br.y - tl.y < 40000) {
        auto surf = Cairo::ImageSurface::create(
            reinterpret_cast<unsigned char*>(const_cast<std::uint32_t*>(m_edit_photo->px.data())),
            Cairo::Surface::Format::RGB24, m_edit_photo->w, m_edit_photo->h, m_edit_photo->w * 4);
        cr->save();
        cr->rectangle(std::max(0.0, tl.x), std::max(0.0, tl.y),
                      std::min<double>(w, br.x) - std::max(0.0, tl.x), std::min<double>(h, br.y) - std::max(0.0, tl.y));
        cr->clip();
        cr->translate(tl.x, tl.y);
        cr->scale((br.x - tl.x) / m_edit_photo->w, (br.y - tl.y) / m_edit_photo->h);
        cr->set_source(surf, 0, 0);
        cr->paint_with_alpha(0.3);
        cr->restore();
    }
    // The frame, dashed.
    cr->set_dash(std::vector<double>{4.0, 4.0}, 0);
    cr->set_line_width(1);
    cr->set_source_rgba(1, 1, 1, 0.5);
    cr->rectangle(tl.x + 0.5, tl.y + 0.5, br.x - tl.x, br.y - tl.y);
    cr->stroke();
    cr->unset_dash();

    const auto path = [&](const PxQuad& q) {
        cr->move_to(q.x[0], q.y[0]);
        for (int i = 1; i < 4; ++i) cr->line_to(q.x[i], q.y[i]);
        cr->close_path();
    };
    for (std::size_t i = 0; i < v.ifs.maps.size(); ++i) {
        const PxQuad q = px_quad(v, v.ifs.maps[i], w, h);
        const bool sel = static_cast<int>(i) == m_sel;
        // The copy's top-left corner, marked: shows its turn and its mirror.
        cr->move_to(q.x[0], q.y[0]);
        cr->line_to(q.x[0] + 0.18 * (q.x[1] - q.x[0]), q.y[0] + 0.18 * (q.y[1] - q.y[0]));
        cr->line_to(q.x[0] + 0.18 * (q.x[3] - q.x[0]), q.y[0] + 0.18 * (q.y[3] - q.y[0]));
        cr->close_path();
        if (sel) cr->set_source_rgba(1.0, 0.8, 0.2, 0.9); else cr->set_source_rgba(1, 1, 1, 0.6);
        cr->fill();
        path(q);
        cr->set_line_width(sel ? 4 : 3);
        cr->set_source_rgba(0, 0, 0, 0.55);
        cr->stroke_preserve();
        cr->set_line_width(sel ? 2 : 1.25);
        if (sel) cr->set_source_rgba(1.0, 0.8, 0.2, 1.0); else cr->set_source_rgba(1, 1, 1, 0.9);
        cr->stroke();
        if (!sel) continue;
        const core::Pt t = turn_handle(q);
        cr->move_to(0.5 * (q.x[0] + q.x[1]), 0.5 * (q.y[0] + q.y[1]));
        cr->line_to(t.x, t.y);
        cr->set_line_width(1.5);
        cr->stroke();
        cr->arc(t.x, t.y, 6, 0, 2 * M_PI);
        cr->fill();
        for (int k = 0; k < 4; ++k) {
            cr->rectangle(q.x[k] - 5, q.y[k] - 5, 10, 10);
            cr->set_source_rgba(0, 0, 0, 0.7);
            cr->fill_preserve();
            cr->set_source_rgba(1.0, 0.8, 0.2, 1.0);
            cr->set_line_width(1.5);
            cr->stroke();
        }
    }
    cr->restore();
}

bool ExplorerView::on_collage_key(guint keyval) {
    const int n = static_cast<int>(m_doc.view().ifs.maps.size());
    switch (keyval) {
    case GDK_KEY_Delete: case GDK_KEY_BackSpace:
        if (m_sel < 0) return false;
        if (core::doc::ifs_remove_map(m_journal, m_doc, static_cast<std::size_t>(m_sel)))
            select_map(std::min(m_sel, n - 2));
        return true;
    case GDK_KEY_f: case GDK_KEY_F:
        if (m_sel < 0) return false;
        core::doc::ifs_flip(m_journal, m_doc, static_cast<std::size_t>(m_sel));
        return true;
    case GDK_KEY_Insert: {
        const int i = core::doc::ifs_add_map(m_journal, m_doc);
        if (i >= 0) select_map(i);
        return true;
    }
    case GDK_KEY_Tab:
        select_map(n > 0 ? (m_sel + 1) % n : -1);
        return true;
    case GDK_KEY_Escape:
        if (m_sel < 0) return false;
        select_map(-1);
        return true;
    default:
        return false;
    }
}

}  // namespace benoit
