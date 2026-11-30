#pragma once
// JuliaPreview -- s004: the Julia set for the point under the cursor, drawn
// live in a corner pane while you hover the Mandelbrot. Every point of the
// Mandelbrot has a Julia set; this shows it before you commit with a
// right-click (which IS a step, core::doc::julia_at -- the preview is not).
//
// GPU when GL came up (a second GpuView fed core::julia_preview); otherwise
// a small CPU render, synchronous -- at this size (about 50k pixels at 256
// iterations) it is a few milliseconds, not worth a thread.
//
// It never takes the pointer (can_target false): hovering over the pane
// still hovers the Mandelbrot under it.
#include "GpuView.hpp"
#include "core/Render.hpp"
#include "core/View.hpp"
#include "widgets/Widgets.hpp"

#include <gtkmm/drawingarea.h>
#include <gtkmm/stack.h>

#include <optional>

namespace benoit {

class JuliaPreview : public Gtk::Box {
public:
    JuliaPreview();
    ~JuliaPreview() override;

    // The view to preview, or nullopt to hide the pane.
    void show_view(const std::optional<core::View>& v);
    // s005: the trap's photo, for both the GPU and the CPU picture.
    void set_photo_source(GpuView::PhotoSource f) { m_photo_source = f; m_gpu.set_photo_source(std::move(f)); }

private:
    void draw_cpu(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h);

    core::View        m_view;
    core::Image       m_img;   // the CPU picture; must outlive the frame that paints it
    Gtk::Stack        m_stack;
    GpuView           m_gpu{[this] { return m_view; }, "shell.preview.gpu"};
    Gtk::DrawingArea  m_cpu;
    widgets::Label    m_caption;
    GpuView::PhotoSource m_photo_source;
};

}  // namespace benoit
