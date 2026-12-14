#include "ExplorerView.hpp"
#include "core/Space.hpp"
#include "Log.hpp"
#include "Registry.hpp"

#include <gtkmm/eventcontrollerkey.h>
#include <gtkmm/eventcontrollermotion.h>
#include <gtkmm/eventcontrollerscroll.h>
#include <gtkmm/gestureclick.h>
#include <gtkmm/gesturedrag.h>
#include <gdk/gdkkeysyms.h>

#include <algorithm>
#include <chrono>
#include <thread>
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
    const core::View now = shown();
    const int sf = std::max(get_scale_factor(), 1);
    const double iw = m_image->w, ih = m_image->h;
    const core::Pt tl = core::to_plane(m_image_view, 0, 0, static_cast<int>(iw), static_cast<int>(ih));
    core::Pt at = core::to_pixel(now, tl.x, tl.y, w, h);
    // Device px of the old image -> logical px of the canvas now.
    double s = (m_image_view.span / ih) / (now.span / h);
    if (now.family == core::Family::Landscape) {   // s013: a camera, not a plane: the last frame, as it was
        at = {0, 0};
        s = static_cast<double>(h) / ih;
    }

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
    draw_blend(cr, w, h);
    if (m_show_keys && !m_shown) draw_keys(cr, w, h);
    if (collage_on()) draw_collage(cr, w, h);
    if (m_paint) draw_brush(cr, w, h);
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
    case Drag::Paint:
        m_drag = Drag::None;
        core::doc::stroke_cancel(m_journal);   // the stroke goes, no step
        return true;
    case Drag::Figure:
        m_drag = Drag::None;
        core::doc::figure_drag_cancel(m_journal);   // the figure goes back, no step
        return true;
    case Drag::Planet: case Drag::Moon:
        m_drag = Drag::None;
        core::doc::planet_drag_cancel(m_journal);   // s020: the planet goes back, no step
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

std::shared_ptr<const core::Image> ExplorerView::land_photo() const {
    const core::View v = m_doc.view();
    return m_photo_source && !v.trap.photo.empty() ? m_photo_source(v.trap.photo) : nullptr;
}

// ── the worker ─────────────────────────────────────────────────────────────
void ExplorerView::request() {
    const int sf = std::max(get_scale_factor(), 1);
    const int w = get_width() * sf, h = get_height() * sf;
    if (w <= 0 || h <= 0) return;
    {
        std::lock_guard lk(m_mx);
        const core::View v = shown();
        // s016: flying over the land, the CPU cannot keep up with every tick;
        // each frame is drawn coarse and finished, and the next one starts
        // from wherever the flight has got to by then.
        const bool live = m_shown.has_value() && (v.family == core::Family::Landscape || v.family == core::Family::Space);   // s017: the sky too
        // s020: dragging a planet is live too: each coarse frame finishes and
        // the next starts from where the planet is now, instead of every move
        // cancelling the last frame before it shows (Scott: "it just lags").
        const bool dragging = m_drag == Drag::Planet || m_drag == Drag::Moon;
        m_job = Job{v, w, h, ++m_gen, nullptr, live || dragging};
        if ((v.trap.on || v.family == core::Family::Ifs || v.family == core::Family::Decode ||
             v.family == core::Family::Landscape) && m_photo_source) m_job->photo = m_photo_source(v.trap.photo);
        if (!live && !dragging) m_cancel = true;   // whatever is in flight is stale now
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
        if (!m_busy.exchange(true)) m_busy_since = clock::now().time_since_epoch().count();
        // s017: the sky is the heaviest CPU picture, so it gets a middle pass
        // too -- something sharp-ish within a moment, the full one after.
        const bool sky = job.view.family == core::Family::Space;
        const int steps[] = {kPreviewStep, sky ? 2 : 0, 1};
        {
            long long total = 0;
            for (int s : steps)
                if (s > 0 && !(job.live && s < kPreviewStep))
                    total += static_cast<long long>((job.w + s - 1) / s) * ((job.h + s - 1) / s);
            m_samples_total = std::max(total, 1LL);
            m_samples_before = 0;
        }
        for (int step : steps) {
            if (step == 0) continue;
            if (job.live && step < kPreviewStep) break;   // the flight moves on before it could finish
            const auto t0 = clock::now();
            core::Image img;
            core::RenderOptions opt;
            opt.step   = step;
            // s017: leave a core for the window, so dialogs and the panel
            // stay quick while a big picture renders.
            opt.threads = std::max(1, static_cast<int>(std::thread::hardware_concurrency()) - 1);
            opt.cancel = &m_cancel;
            opt.photo  = job.photo.get();
            m_rows = 0;
            m_rows_total = (job.h + step - 1) / step;
            m_pass_step = step;
            m_samples_per_row = (job.w + step - 1) / step;
            opt.rows_done = &m_rows;
            m_reports = job.view.family != core::Family::Ifs && job.view.family != core::Family::Decode &&
                        job.view.family != core::Family::Landscape;
            if (!core::render(job.view, job.w, job.h, img, opt)) break;   // superseded
            const double ms = std::chrono::duration<double, std::milli>(clock::now() - t0).count();
            {
                std::lock_guard lk(m_mx);
                m_done = Done{std::move(img), job.view, job.gen, step == 1, ms};
            }
            m_dispatch.emit();
            m_samples_before += static_cast<long long>(m_rows_total.load()) * m_samples_per_row.load();
            m_rows = 0;
        }
        {   // s019: idle, unless another request is already waiting
            std::lock_guard lk(m_mx);
            if (!m_job) m_busy = false;
        }
    }
}

ExplorerView::Progress ExplorerView::progress() const {
    Progress p;
    p.busy = m_busy.load();
    if (!p.busy) return p;
    using clock = std::chrono::steady_clock;
    p.seconds = std::chrono::duration<double>(clock::now().time_since_epoch() -
                                              clock::duration(m_busy_since.load())).count();
    const double done = static_cast<double>(m_samples_before.load()) +
                        static_cast<double>(m_rows.load()) * static_cast<double>(m_samples_per_row.load());
    const long long total = m_samples_total.load();
    p.frac = total > 0 && m_reports.load() ? std::clamp(done / static_cast<double>(total), 0.0, 1.0) : -1;
    p.sharpening = m_pass_step.load() == 1;
    return p;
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
        interrupt();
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
        if (!shift && !ctrl && m_paint) {
            double u = 0, v = 0;
            if (photo_uv(x, y, u, v)) {
                m_drag = Drag::Paint;
                m_last_u = u; m_last_v = v;
                core::doc::stroke_begin(m_journal, m_doc, m_brush, u, v);
            }
            return;
        }
        if (m_doc.view().family == core::Family::Landscape) {   // s014: figures
            const core::View v = m_doc.view();
            const auto photo = land_photo();
            if (shift) {   // place one where the land is under the pointer
                double gx = 0, gy = 0;
                if (core::land_pick(v, view_w(), view_h(), x, y, gx, gy, photo.get())) {
                    core::Figure f;
                    f.kind = m_figure_kind ? m_figure_kind() : core::FigureKind::Traveller;
                    if (f.kind == core::FigureKind::Photo && !core::figure_sprite(f.kind, photo.get()))
                        f.kind = core::FigureKind::Traveller;   // no photo (or no subject in it)
                    f.x = gx; f.y = gy;
                    f.size = core::figure_size_for(std::hypot(gx - v.cx, gy - v.cy));
                    const int i = core::doc::figure_add(m_journal, m_doc, f);
                    if (i >= 0) select_figure(i);
                }
                m_drag = Drag::None;
                return;
            }
            const int i = core::figure_at(v, view_w(), view_h(), x, y, photo.get());
            if (i >= 0) {
                select_figure(i);
                m_fig0 = v.land.figures[static_cast<std::size_t>(i)];
                m_drag = Drag::Figure;
                core::doc::figure_drag_begin(m_journal);
                return;
            }
        }
        if (!shift && !ctrl && m_doc.view().family == core::Family::Space) {   // s020: grab a planet
            const core::View v = m_doc.view();
            const core::Pt p = core::to_plane(v, x, y, view_w(), view_h());
            const int mi = core::moon_at(v.space, p.x, p.y);   // a moon first: it is small, and beside its planet
            if (mi >= 0) {
                const auto& P = v.space.planets[static_cast<std::size_t>(mi)];
                double mx = 0, my = 0, mr = 0;
                core::moon_spot(P, mx, my, mr);
                m_planet = mi;
                m_pdx = mx - p.x; m_pdy = my - p.y;
                m_drag = Drag::Moon;
                set_cursor("grabbing");
                core::doc::moon_drag_begin(m_journal);
                if (m_on_planet) m_on_planet(mi);
                return;
            }
            const int i = core::planet_at(v.space, p.x, p.y);
            if (i >= 0) {
                const auto& P = v.space.planets[static_cast<std::size_t>(i)];
                m_planet = i;
                m_pdx = P.x - p.x; m_pdy = P.y - p.y;
                m_drag = Drag::Planet;
                set_cursor("grabbing");
                core::doc::planet_drag_begin(m_journal);
                if (m_on_planet) m_on_planet(i);
                return;
            }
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
    drag->signal_drag_update().connect([this, g = drag.get()](double dx, double dy) {
        switch (m_drag) {
        case Drag::Paint: {
            double sx = 0, sy = 0, u = 0, v = 0;
            g->get_start_point(sx, sy);
            m_px = sx + dx; m_py = sy + dy;
            if (!photo_uv(m_px, m_py, u, v)) break;
            // A point per quarter brush radius is plenty: the brush does not pile up.
            if (std::hypot(u - m_last_u, (v - m_last_v) * m_doc.view().ifs.frame_h) < 0.25 * m_brush.radius) {
                queue_draw();   // the brush circle follows anyway
                break;
            }
            m_last_u = u; m_last_v = v;
            core::doc::stroke_to(m_journal, m_doc, u, v);
            break;
        }
        case Drag::Pan:
            core::doc::pan_to(m_journal, m_doc, dx, dy, view_w(), view_h());
            break;
        case Drag::Figure: {   // s014: the figure follows the pointer over the land
            double sx = 0, sy = 0, gx = 0, gy = 0;
            g->get_start_point(sx, sy);
            core::View v = m_doc.view();
            v.land.figures.clear();   // pick the land, not the figure itself
            if (m_fig_sel >= 0 && core::land_pick(v, view_w(), view_h(), sx + dx, sy + dy, gx, gy, land_photo().get())) {
                core::Figure f = m_fig0;
                f.x = gx; f.y = gy;
                core::doc::figure_set(m_journal, m_doc, static_cast<std::size_t>(m_fig_sel), f);
            }
            break;
        }
        case Drag::Planet: {   // s020: it follows the pointer, held where it was grabbed
            double sx = 0, sy = 0;
            g->get_start_point(sx, sy);
            const core::Pt p = core::to_plane(m_doc.view(), sx + dx, sy + dy, view_w(), view_h());
            if (m_planet >= 0)
                core::doc::planet_move(m_journal, m_doc, static_cast<std::size_t>(m_planet), p.x + m_pdx, p.y + m_pdy);
            break;
        }
        case Drag::Moon: {   // s020: the moon round its planet
            double sx = 0, sy = 0;
            g->get_start_point(sx, sy);
            const core::Pt p = core::to_plane(m_doc.view(), sx + dx, sy + dy, view_w(), view_h());
            if (m_planet >= 0)
                core::doc::moon_move(m_journal, m_doc, static_cast<std::size_t>(m_planet), p.x + m_pdx, p.y + m_pdy);
            break;
        }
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
        } else if (was == Drag::Figure) {
            core::doc::figure_drag_end(m_journal);   // one step per drag of a figure
        } else if (was == Drag::Planet || was == Drag::Moon) {
            core::doc::planet_drag_end(m_journal);   // s020: one step per drag of a planet
            set_cursor(m_over_planet ? "grab" : "default");
            request();   // the full picture, now the planet has landed
        } else if (was == Drag::Pan) {
            core::doc::pan_end(m_journal);   // whatever moved is kept, as one step
        } else if (was == Drag::Paint) {
            core::doc::stroke_end(m_journal);   // one step per stroke
        } else if (was == Drag::BoxIn || was == Drag::BoxOut) {
            queue_draw();                    // the box goes away either way
            core::doc::zoom_to_box(m_journal, m_doc, m_bx0, m_by0, m_bx1, m_by1,
                                   view_w(), view_h(), was == Drag::BoxOut);
        }
    };
    drag->signal_drag_end().connect([finish](double, double) { finish(); });
    drag->signal_cancel().connect([finish](const Gdk::EventSequence*) { finish(); });
    add_controller(drag);

    // s008: the middle button pans, in any mode (painting takes the left).
    auto mid = Gtk::GestureDrag::create();
    mid->set_button(GDK_BUTTON_MIDDLE);
    mid->signal_drag_begin().connect([this](double, double) {
        interrupt();
        if (m_drag != Drag::None) return;
        m_drag = Drag::Pan;
        core::doc::pan_begin(m_journal, m_doc);
    });
    mid->signal_drag_update().connect([this](double dx, double dy) {
        if (m_drag == Drag::Pan) core::doc::pan_to(m_journal, m_doc, dx, dy, view_w(), view_h());
    });
    const auto mid_end = [this] {
        if (m_drag != Drag::Pan) return;
        m_drag = Drag::None;
        core::doc::pan_end(m_journal);
    };
    mid->signal_drag_end().connect([mid_end](double, double) { mid_end(); });
    mid->signal_cancel().connect([mid_end](const Gdk::EventSequence*) { mid_end(); });
    add_controller(mid);

    // Right-click on the Mandelbrot: the Julia set for that point.
    auto click = Gtk::GestureClick::create();
    click->set_button(GDK_BUTTON_SECONDARY);
    click->signal_pressed().connect([this](int, double x, double y) {
        interrupt();
        if (m_doc.view().family == core::Family::Landscape) {   // s014: right-click a figure removes it
            const int i = core::figure_at(m_doc.view(), view_w(), view_h(), x, y, land_photo().get());
            if (i >= 0 && core::doc::figure_remove(m_journal, m_doc, static_cast<std::size_t>(i))) select_figure(-1);
            return;
        }
        core::doc::julia_at(m_journal, m_doc, x, y, view_w(), view_h());
    });
    add_controller(click);

    // Wheel: zoom about the pointer. Notches inside 1.5 s merge into one step.
    auto scroll = Gtk::EventControllerScroll::create();
    scroll->set_flags(Gtk::EventControllerScroll::Flags::VERTICAL |
                      Gtk::EventControllerScroll::Flags::DISCRETE);
    scroll->signal_scroll().connect([this](double, double dy) {
        if (dy == 0) return false;
        interrupt();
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
        if (m_paint) queue_draw();   // the brush follows the pointer
        if (collage_on() && m_drag == Drag::None) {
            const Hit h = hit_test(x, y);
            set_cursor(h.kind == Drag::MapMove ? "move" : h.kind == Drag::MapScale ? "nwse-resize"
                     : h.kind == Drag::MapTurn ? "grab" : "default");
        }
        if (m_drag == Drag::None && m_doc.view().family == core::Family::Space) {   // s020: planets can be grabbed
            const core::View v = m_doc.view();
            const core::Pt q = core::to_plane(v, x, y, view_w(), view_h());
            const bool over = !v.space.planets.empty() &&
                              (core::planet_at(v.space, q.x, q.y) >= 0 || core::moon_at(v.space, q.x, q.y) >= 0);
            if (over != m_over_planet) { m_over_planet = over; set_cursor(over ? "grab" : "default"); }
        }
        if (m_on_hover) m_on_hover(core::to_plane(m_doc.view(), x, y, view_w(), view_h()));
    });
    motion->signal_leave().connect([this] {
        m_px = m_py = -1;
        if (m_paint) queue_draw();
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
    if (keyval == GDK_KEY_space) {   // s010: fly / stop
        activate_action("win.play-flight");
        return true;
    }
    if (m_shown && keyval == GDK_KEY_Escape) { interrupt(); return true; }
    interrupt();   // any other key lands the flight first
    if (keyval == GDK_KEY_k || keyval == GDK_KEY_K) {   // s010: this view is a key
        activate_action("win.add-key");
        return true;
    }
    if (m_paint && on_paint_key(keyval)) return true;
    if (collage_on() && on_collage_key(keyval)) return true;
    if (keyval == GDK_KEY_b || keyval == GDK_KEY_B) {   // s008: paint the mask
        activate_action("win.paint-mask");
        return true;
    }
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

// ── blend / mask (s008) ────────────────────────────────────────────────────
void ExplorerView::set_painting(bool on) {
    if (on == m_paint) return;
    if (!on && m_drag == Drag::Paint) cancel_drag();
    m_paint = on;
    set_cursor(on ? "crosshair" : "default");
    queue_draw();
}

void ExplorerView::set_brush(const core::Stroke& b) {
    m_brush = b;
    m_brush.pts.clear();
    m_brush.radius = static_cast<float>(std::clamp(static_cast<double>(m_brush.radius), core::kMinBrush, core::kMaxBrush));
    m_brush.hardness = std::clamp(m_brush.hardness, 0.0f, 1.0f);
    if (m_paint) queue_draw();
}

bool ExplorerView::photo_uv(double x, double y, double& u, double& v) {
    const core::View now = m_doc.view();
    const auto photo = m_photo_source && !now.trap.photo.empty() ? m_photo_source(now.trap.photo) : nullptr;
    if (!photo || photo->empty()) return false;
    const core::Frame f = core::photo_frame(now, static_cast<double>(photo->h) / photo->w);
    const core::Pt p = core::to_plane(now, x, y, view_w(), view_h());
    u = (p.x - (f.cx - f.w / 2)) / f.w;
    v = ((f.cy + f.h / 2) - p.y) / f.h;
    return std::isfinite(u) && std::isfinite(v);
}

bool ExplorerView::on_paint_key(guint keyval) {
    switch (keyval) {
    case GDK_KEY_x: case GDK_KEY_X:
        m_brush.fractal = !m_brush.fractal;
        break;
    case GDK_KEY_bracketleft:
        m_brush.radius = static_cast<float>(std::max(core::kMinBrush, m_brush.radius / 1.25));
        break;
    case GDK_KEY_bracketright:
        m_brush.radius = static_cast<float>(std::min(core::kMaxBrush, m_brush.radius * 1.25));
        break;
    case GDK_KEY_Escape:
        activate_action("win.paint-mask");   // leave painting
        return true;
    default:
        return false;
    }
    queue_draw();
    if (m_on_brush) m_on_brush();
    return true;
}

// The photo over the picture, see-through where the mask says fractal. Made
// at device pixels and kept until the view, the size or the photo changes.
void ExplorerView::draw_blend(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
    const core::View now = shown();
    if (!now.blend.on || now.trap.photo.empty() || !m_photo_source) return;
    const auto photo = m_photo_source(now.trap.photo);
    if (!photo || photo->empty()) return;
    const core::Mask* subject = m_mask_source ? m_mask_source() : nullptr;
    const int sf = std::max(get_scale_factor(), 1);
    const int dw = w * sf, dh = h * sf;
    if (dw <= 0 || dh <= 0) return;
    if (m_layer.empty() || !(now == m_layer_view) || m_layer_w != dw || m_layer_h != dh ||
        m_layer_photo != photo.get() || m_layer_subject != subject) {
        const auto& mask = m_mask_cache.get(now.blend, static_cast<double>(photo->h) / photo->w, subject);
        core::blend_layer(now, dw, dh, *photo, mask, m_layer);
        m_layer_view = now; m_layer_w = dw; m_layer_h = dh;
        m_layer_photo = photo.get(); m_layer_subject = subject;
    }
    auto surf = Cairo::ImageSurface::create(reinterpret_cast<unsigned char*>(m_layer.px.data()),
                                            Cairo::Surface::Format::ARGB32, m_layer.w, m_layer.h, m_layer.w * 4);
    cr->save();
    cr->scale(1.0 / sf, 1.0 / sf);
    cr->set_source(surf, 0, 0);
    cr->paint();
    cr->restore();
}

// While painting: the photo's frame, dashed, and the brush as a circle --
// solid for the fractal, dashed for the photo, the inner ring its hard core.
void ExplorerView::draw_brush(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
    const core::View now = m_doc.view();
    const auto photo = m_photo_source && !now.trap.photo.empty() ? m_photo_source(now.trap.photo) : nullptr;
    if (!photo || photo->empty()) return;
    const core::Frame f = core::photo_frame(now, static_cast<double>(photo->h) / photo->w);
    const core::Pt a = core::to_pixel(now, f.cx - f.w / 2, f.cy + f.h / 2, w, h);
    const core::Pt b = core::to_pixel(now, f.cx + f.w / 2, f.cy - f.h / 2, w, h);
    const auto line = [&](bool dashed) {
        cr->set_dash(dashed ? std::vector<double>{5.0, 4.0} : std::vector<double>{}, 0);
        cr->set_line_width(3);
        cr->set_source_rgba(0, 0, 0, 0.55);
        cr->stroke_preserve();
        cr->set_line_width(1.25);
        cr->set_source_rgba(1, 1, 1, 0.9);
        cr->stroke();
    };
    cr->save();
    if (std::fabs(b.x - a.x) < 1e5 && std::fabs(b.y - a.y) < 1e5) {
        cr->rectangle(a.x + 0.5, a.y + 0.5, b.x - a.x, b.y - a.y);
        line(true);
    }
    if (m_px >= 0 && m_py >= 0) {
        const double r = m_brush.radius * f.w / now.span * h;
        if (r > 0.5 && r < 1e5) {
            cr->arc(m_px, m_py, r, 0, 2 * M_PI);
            line(!m_brush.fractal);
            if (m_brush.hardness > 0.05f && m_brush.hardness < 0.95f) {
                cr->arc(m_px, m_py, r * m_brush.hardness, 0, 2 * M_PI);
                cr->set_dash(std::vector<double>{2.0, 3.0}, 0);
                cr->set_line_width(1);
                cr->set_source_rgba(1, 1, 1, 0.6);
                cr->stroke();
            }
        }
    }
    cr->restore();
}

// ── flight (s010) ──────────────────────────────────────────────────────────
void ExplorerView::set_shown(std::optional<core::View> v) {
    const bool was = m_shown.has_value();
    m_shown = std::move(v);
    if (!m_shown && was) m_image.reset();   // the flight's last frame is not the document's view
    queue_draw();
    if (m_cpu) request();
}

// The keys as the frames they show (the canvas' shape, their span tall),
// numbered; the path between them as dots along each leg's centres.
void ExplorerView::draw_keys(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
    const core::View now = m_doc.view();
    const auto& keys = now.track.keys;
    if (keys.empty() || now.family == core::Family::Landscape) return;   // s013: no map to draw them on
    const auto px = [&](double x, double y) { return core::to_pixel(now, x, y, w, h); };
    const auto sane = [&](core::Pt p) { return std::fabs(p.x) < 1e5 && std::fabs(p.y) < 1e5; };
    cr->save();
    // The path.
    std::vector<core::Leg> legs;
    for (std::size_t i = 0; i + 1 < keys.size(); ++i) legs.push_back(core::leg_between(keys[i], keys[i + 1]));
    if (now.track.loop && keys.size() > 1) legs.push_back(core::leg_between(keys.back(), keys.front()));
    for (const auto& l : legs)
        for (int k = 0; k <= 60; ++k) {
            const core::Key c = l.at(l.S * k / 60);
            const core::Pt p = px(c.cx, c.cy);
            if (!sane(p)) continue;
            cr->arc(p.x, p.y, 1.6, 0, 2 * M_PI);
            cr->set_source_rgba(0, 0, 0, 0.5);
            cr->fill_preserve();
            cr->set_source_rgba(1, 1, 1, 0.75);
            cr->set_line_width(0.6);
            cr->stroke();
        }
    // The frames.
    for (std::size_t i = 0; i < keys.size(); ++i) {
        const core::Key& k = keys[i];
        const core::Pt c = px(k.cx, k.cy);
        if (!sane(c)) continue;
        const double kh = k.span / now.span * h, kw = kh * w / std::max(h, 1);
        if (kh > 4.0 * h) continue;   // a key far bigger than the window frames nothing here
        if (kh >= 6) {
            cr->rectangle(c.x - kw / 2 + 0.5, c.y - kh / 2 + 0.5, kw, kh);
            cr->set_line_width(3);
            cr->set_source_rgba(0, 0, 0, 0.5);
            cr->stroke_preserve();
            cr->set_line_width(1.25);
            cr->set_source_rgba(1.0, 0.85, 0.3, 0.95);
            cr->stroke();
        } else {
            cr->arc(c.x, c.y, 3.5, 0, 2 * M_PI);
            cr->set_source_rgba(1.0, 0.85, 0.3, 0.95);
            cr->fill();
        }
        const std::string n = std::to_string(i + 1);
        const double lx = kh >= 6 ? c.x - kw / 2 + 4 : c.x + 6, ly = kh >= 6 ? c.y - kh / 2 + 14 : c.y + 4;
        cr->set_font_size(12);
        cr->move_to(lx, ly);
        cr->text_path(n);
        cr->set_line_width(3);
        cr->set_source_rgba(0, 0, 0, 0.7);
        cr->stroke_preserve();
        cr->set_source_rgba(1.0, 0.85, 0.3, 1.0);
        cr->fill();
    }
    cr->restore();
}

}  // namespace benoit
