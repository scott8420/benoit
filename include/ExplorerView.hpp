#pragma once
// ExplorerView -- the canvas: draws the document's view, and turns pointer and
// keys into the document's verbs. s002's CPU path; s003 puts a GtkGLArea
// shader in front of it and keeps this as the fallback past single precision.
//
// ── what it owns, what it doesn't ──────────────────────────────────────────
// It does NOT own the model. The Shell owns the Document and its journal and
// hands both in; every write here is a core::doc verb (the one door). The
// canvas owns only how the picture gets made:
//
//   * ONE render worker thread. request() hands it the latest view and size;
//     a newer request cancels the one in flight (core::RenderOptions::cancel),
//     so a fast scroll never queues a backlog.
//   * Two passes per request: a coarse preview (step 4, 1/16 the work), then
//     the full image. Each lands on the UI thread through a Glib::Dispatcher.
//   * Between request and result it draws the LAST image, moved and scaled to
//     where the new view puts it -- so a drag or a zoom follows the pointer at
//     once, before a single new pixel is computed.
//   * HiDPI: renders at the widget's scale factor, draws at 1/scale.
#include "core/Render.hpp"
#include "core/View.hpp"

#include <gtkmm/drawingarea.h>
#include <glibmm/dispatcher.h>

#include <atomic>
#include <cstdint>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

namespace benoit {

class ExplorerView : public Gtk::DrawingArea {
public:
    ExplorerView(core::Document& doc, core::DocJournal& journal);
    ~ExplorerView() override;

    // The document changed: draw what we have moved to the new view, and ask
    // the worker for the real thing.
    void refresh();

    // s003: who draws the picture. On (the default) this canvas renders on the
    // CPU as in s002. Off: the GPU view underneath draws it, and this canvas
    // is transparent -- it still hears every input and draws the zoom box.
    // Turning it back on throws the old image away (it is stale) and renders.
    void set_cpu_active(bool on);
    bool cpu_active() const { return m_cpu; }

    // The canvas' size in logical pixels, for verbs that take a pixel (the
    // Shell's Home button needs none, but zoom keys do).
    int view_w() const { return std::max(get_width(), 1); }
    int view_h() const { return std::max(get_height(), 1); }

    // Hooks for the Shell: where the pointer is in the plane (nullopt when it
    // leaves), and how long the last full render took.
    void set_on_hover(std::function<void(std::optional<core::Pt>)> f) { m_on_hover = std::move(f); }
    void set_on_rendered(std::function<void(double ms, int w, int h)> f) { m_on_rendered = std::move(f); }
    // s019 (Scott: "a progress bar or spinny"): is the CPU still at work on
    // the picture, how long it has been at it, and how far the pass it is on
    // has got (0 .. 1; -1 when the family does not say). Any thread may ask.
    struct Progress { bool busy = false; double seconds = 0; double frac = -1; bool sharpening = false; };
    Progress progress() const;
    // s005: the trap's photo by path (the Shell's Photos cache). Asked on the
    // UI thread at each request; the job keeps the image alive while it runs.
    using PhotoSource = std::function<std::shared_ptr<const core::Image>(const std::string&)>;
    void set_photo_source(PhotoSource f) { m_photo_source = std::move(f); }

    // s006: the COLLAGE EDITOR, while the family is IFS and editing is on.
    // The maps are drawn as the frame's copies over a faint photo; drag inside
    // a copy to move it, a corner to scale it, the round handle to turn it --
    // each drag one step. Keys: Delete removes the selected copy, F flips it,
    // Insert adds one, Tab picks the next, Esc lets go. The selection is a
    // view of the window's, not the document's: it is not a step.
    void set_editing(bool on);
    bool editing() const { return m_edit; }
    int  selected_map() const { return m_sel; }
    void select_map(int i);
    void set_on_selection(std::function<void()> f) { m_on_selection = std::move(f); }
    // s014: Shift+click on a landscape places a figure of this kind; the
    // figure last placed or dragged is "selected" (the panel's size acts on it).
    void set_figure_kind(std::function<core::FigureKind()> f) { m_figure_kind = std::move(f); }
    int  selected_figure() const { return m_fig_sel; }
    void select_figure(int i) { m_fig_sel = i; if (m_on_selection) m_on_selection(); }
    // s020: a planet was grabbed on the canvas (the Space panel shows it).
    void set_on_planet(std::function<void(int)> f) { m_on_planet = std::move(f); }

    // s008: BLEND / MASK. With the view's blend on, the photo is drawn over
    // the picture in its frame (core::blend_layer), see-through where the
    // mask says fractal -- the same layer on the GPU's picture and the CPU's.
    // PAINTING is a mode of the canvas (B): a plain drag paints a stroke with
    // the brush (one step per stroke); X swaps fractal / photo, [ and ] size
    // the brush, Esc leaves. Wheel zoom and Shift/Ctrl boxes still work;
    // the middle button pans, always.
    using MaskSource = std::function<const core::Mask*()>;
    void set_mask_source(MaskSource f) { m_mask_source = std::move(f); }
    void set_painting(bool on);
    bool painting() const { return m_paint; }
    void set_brush(const core::Stroke& b);
    const core::Stroke& brush() const { return m_brush; }
    void set_on_brush(std::function<void()> f) { m_on_brush = std::move(f); }

    // s010: the FLIGHT. While a flight plays, the canvas shows that view (not
    // the document's) -- set_shown(view); nullopt goes back. Any pointer or
    // key input while flying calls on_interrupt first (the Shell stops it).
    // With show_keys, the track's keys are drawn as frames, numbered, with
    // the path between their centres dotted.
    void set_shown(std::optional<core::View> v);
    core::View shown() const { return m_shown ? *m_shown : m_doc.view(); }
    bool flying() const { return m_shown.has_value(); }
    void set_on_interrupt(std::function<void()> f) { m_on_interrupt = std::move(f); }
    void set_show_keys(bool on) { m_show_keys = on; queue_draw(); }

    // The Landscape's photo, if any (s014; s016: the flight finds its ground with it).
    std::shared_ptr<const core::Image> land_photo() const;

private:
    struct Job {
        core::View view;
        int        w = 0, h = 0;   // device pixels
        unsigned   gen = 0;
        std::shared_ptr<const core::Image> photo;   // s005: the trap's, if on and loaded
        bool       live = false;   // s016: a frame of a flight over the land (preview only)
    };
    struct Done {
        core::Image image;
        core::View  view;
        unsigned    gen = 0;
        bool        full = false;
        double      ms = 0;
    };

    void draw(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h);
    void request();
    void worker_loop(std::stop_token st);
    void on_done();
    void build_input();
    bool on_key(guint keyval, Gdk::ModifierType state);

    core::Document&   m_doc;
    core::DocJournal& m_journal;

    // What is on screen: the last image that came back, and the view it shows.
    std::optional<core::Image> m_image;
    core::View                 m_image_view;
    unsigned                   m_shown_gen = 0;
    bool                       m_cpu = true;

    // Pointer state.
    double m_px = -1, m_py = -1;        // last pointer position (logical px)
    // What the primary-button drag is doing, decided at press by the
    // modifiers: plain = pan (s002), Shift = box in, Ctrl = box out (s003).
    // Not Alt: GNOME may take Alt/Super+drag to move the window.
    enum class Drag { None, Pan, BoxIn, BoxOut, MapMove, MapScale, MapTurn, Paint, Figure, Planet, Moon };
    // s020: a planet grabbed in the sky: which, and where it sat from the pointer.
    int    m_planet = -1;
    bool   m_over_planet = false;   // the pointer is on one (a grab hand)
    double m_pdx = 0, m_pdy = 0;
    std::function<void(int)> m_on_planet;
    Drag   m_drag = Drag::None;
    double m_bx0 = 0, m_by0 = 0, m_bx1 = 0, m_by1 = 0;   // the box, logical px
    void   draw_box(const Cairo::RefPtr<Cairo::Context>& cr);
    bool   cancel_drag();                // Esc mid-drag; true if there was one
    void   draw_overlays(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h);

    // The collage editor (s006).
    bool   collage_on() const;           // editing, and the family is IFS
    void   draw_collage(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h);
    struct Hit { Drag kind = Drag::None; int map = -1; };
    Hit    hit_test(double x, double y) const;
    bool   on_collage_key(guint keyval);
    bool   m_edit = false;
    int    m_sel  = -1;
    core::Map m_map0;                    // the map at press
    double m_cx0 = 0, m_cy0 = 0;         // its centre at press, logical px
    double m_px0 = 0, m_py0 = 0;         // the press point
    std::shared_ptr<const core::Image> m_edit_photo;   // the faint photo being painted
    std::function<void()> m_on_selection;
    std::function<core::FigureKind()> m_figure_kind;   // s014
    int  m_fig_sel = -1;
    core::Figure m_fig0;

    // Blend / mask (s008).
    void   draw_blend(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h);
    void   draw_brush(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h);
    bool   photo_uv(double x, double y, double& u, double& v);   // canvas px -> the photo's (u, v)
    bool   on_paint_key(guint keyval);
    bool   m_paint = false;
    core::Stroke m_brush;                // the brush's settings (pts unused)
    double m_last_u = 0, m_last_v = 0;   // the stroke's last point
    core::MaskCache m_mask_cache;
    core::Image     m_layer;             // the last layer, and what it was made for
    core::View      m_layer_view;
    int             m_layer_w = 0, m_layer_h = 0;
    const core::Image* m_layer_photo = nullptr;
    const core::Mask*  m_layer_subject = nullptr;
    MaskSource            m_mask_source;

    // Flight (s010).
    void   draw_keys(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h);
    void   interrupt() { if (m_shown && m_on_interrupt) m_on_interrupt(); }
    std::optional<core::View> m_shown;
    bool                  m_show_keys = true;
    std::function<void()> m_on_interrupt;
    std::function<void()> m_on_brush;

    // The worker.
    std::mutex              m_mx;
    std::condition_variable_any m_cv;
    std::optional<Job>      m_job;       // the latest request, not yet taken
    std::optional<Done>     m_done;      // the latest result, not yet shown
    std::atomic<bool>       m_cancel{false};
    std::atomic<bool>       m_busy{false};      // s019: progress
    std::atomic<bool>       m_reports{false};   // the family counts its rows
    std::atomic<int>        m_rows{0}, m_rows_total{0}, m_pass_step{0};
    // s020: ONE bar over all the passes (coarse, middle, full), weighted by
    // the samples each takes, so it never runs to 100% and starts again.
    std::atomic<long long>  m_samples_before{0}, m_samples_per_row{0}, m_samples_total{0};
    std::atomic<std::int64_t> m_busy_since{0};  // steady_clock ticks
    unsigned                m_gen = 0;   // UI thread only
    Glib::Dispatcher        m_dispatch;
    std::jthread            m_thread;    // LAST: joins before the rest goes

    std::function<void(std::optional<core::Pt>)> m_on_hover;
    std::function<void(double, int, int)>         m_on_rendered;
    PhotoSource                                   m_photo_source;
};

}  // namespace benoit
