#include "JuliaPreview.hpp"
#include "Registry.hpp"
#include "core/Render.hpp"

#include <cmath>
#include <format>

namespace benoit {

namespace {
constexpr int kW = 256, kH = 192;
}  // namespace

JuliaPreview::JuliaPreview()
    : Gtk::Box(Gtk::Orientation::VERTICAL, 0), m_caption("shell.preview.caption") {
    set_name("shell.preview");
    registry::add("shell.preview", this);
    add_css_class("julia-preview");
    set_can_target(false);
    set_halign(Gtk::Align::END);
    set_valign(Gtk::Align::END);
    set_margin(12);

    m_gpu.set_size_request(kW, kH);
    m_cpu.set_size_request(kW, kH);
    m_cpu.set_draw_func(sigc::mem_fun(*this, &JuliaPreview::draw_cpu));
    m_stack.add(m_gpu, "gpu");
    m_stack.add(m_cpu, "cpu");
    m_stack.set_visible_child("gpu");
    // No GL (or no shader): the CPU draws the preview instead.
    m_gpu.set_on_ready([this](bool ok) {
        if (ok) return;
        m_stack.set_visible_child("cpu");
        m_cpu.queue_draw();   // the GL area only realizes once shown: draw what it was asked for
    });
    append(m_stack);

    m_caption.add_css_class("julia-preview-caption");
    m_caption.set_xalign(0.0f);
    append(m_caption);
    set_visible(false);
}

JuliaPreview::~JuliaPreview() { registry::remove(this); }

void JuliaPreview::show_view(const std::optional<core::View>& v) {
    if (!v) { set_visible(false); return; }
    m_view = *v;
    m_caption.set_text(std::format("Julia  c = {:.4f} {} {:.4f}i   right-click to open",
                                   v->jr, v->ji < 0 ? "−" : "+", std::fabs(v->ji)));
    set_visible(true);
    if (m_stack.get_visible_child_name() == "gpu") m_gpu.refresh();
    else                                           m_cpu.queue_draw();
}

void JuliaPreview::draw_cpu(const Cairo::RefPtr<Cairo::Context>& cr, int w, int h) {
    // Kept in a member, not a local: GTK may read the surface's pixels after
    // this function returns, when it composites the frame.
    core::RenderOptions opt;
    opt.threads = 1;   // a few ms; the UI thread is fine
    std::shared_ptr<const core::Image> photo;
    if (m_view.trap.on && m_photo_source) photo = m_photo_source(m_view.trap.photo);
    opt.photo = photo.get();
    core::render(m_view, w, h, m_img, opt);
    auto surf = Cairo::ImageSurface::create(reinterpret_cast<unsigned char*>(m_img.px.data()),
                                            Cairo::Surface::Format::RGB24, m_img.w, m_img.h, m_img.w * 4);
    cr->set_source(surf, 0, 0);
    cr->paint();
}

}  // namespace benoit
