#pragma once
// GpuView -- the live view on the GPU (s003): a GtkGLArea whose fragment
// shader runs the same escape-time loop as core::escape, one pixel per
// fragment, every frame. The CPU renderer (ExplorerView) is the reference it
// is checked against and the fallback when the GPU can't be trusted:
//
//   * past SINGLE PRECISION. The shader works in fp32 (Asahi's GPU may have
//     no fp64 at all -- REQUIREMENTS). A pixel must stay well above fp32's
//     resolution at the view's centre, so gpu_can_draw() says no once the
//     pixel is under ~4e-7 x max(1, |centre|): about x7500 on a 1000-px-high
//     window. The Shell then hands the picture to the CPU, which goes on in
//     doubles to the x1e12 limit.
//   * when there is no GL at all, or the shader won't compile: available()
//     stays false and the CPU draws everything, as in s002.
//
// It draws only. It hears no input and writes nothing: the ExplorerView
// floats over it (transparent while the GPU is drawing), owns the pointer
// and the keys, and turns them into core::doc verbs as before.
//
// The palette goes up as a 1024-texel wrap-around texture sampled from
// core::Palette::at(), so the shader and the CPU colour the same smooth count
// the same way (to within one texel's interpolation).
#include "core/Image.hpp"
#include "core/View.hpp"

#include <gtkmm/glarea.h>

#include <functional>
#include <memory>
#include <optional>
#include <string>

namespace benoit {

class GpuView : public Gtk::GLArea {
public:
    // `source` says what to draw (the document's view for the main canvas;
    // s004: the Julia set under the cursor for the preview pane). `name` is
    // its registry name.
    GpuView(std::function<core::View()> source, const std::string& name);
    ~GpuView() override;

    // GL came up and the shader compiled. False until realize, and for good
    // if either failed.
    bool available() const { return m_ok; }
    // Can fp32 draw this view at this size without visible error?
    static bool gpu_can_draw(const core::View& v, int h_px);
    // A human line for the report drawer: "OpenGL 4.5 (llvmpipe)" or why not.
    const std::string& describe() const { return m_describe; }

    // Called once, when available() settles after realize.
    void set_on_ready(std::function<void(bool ok)> f) { m_on_ready = std::move(f); }

    void refresh() { queue_render(); }

    // s005: the trap's photo by path (the Shell's Photos cache). Uploaded as a
    // second texture whenever the image it returns changes.
    using PhotoSource = std::function<std::shared_ptr<const core::Image>(const std::string&)>;
    void set_photo_source(PhotoSource f) { m_photo_source = std::move(f); }

private:
    void on_gl_realize();
    void on_gl_unrealize();
    bool on_gl_render(const Glib::RefPtr<Gdk::GLContext>& ctx);
    void upload_palette(const core::Palette& pal);
    void upload_photo(const std::shared_ptr<const core::Image>& img);

    std::function<core::View()> m_source;
    bool        m_ok = false;
    std::string m_describe = "not started";
    std::optional<core::Palette> m_palette_up;   // the palette now in the texture
    unsigned    m_prog = 0, m_vao = 0, m_tex = 0;
    int         m_u_centre = -1, m_u_scale = -1, m_u_size = -1, m_u_julia = -1,
                m_u_iter = -1, m_u_family = -1, m_u_inside = -1, m_u_pal = -1, m_u_density = -1;
    std::function<void(bool)> m_on_ready;
    PhotoSource m_photo_source;
    std::shared_ptr<const core::Image> m_photo_up;   // the photo now in m_photo_tex (kept: no address reuse)
    unsigned    m_photo_tex = 0;
    int         m_u_trap = -1, m_u_trap_c = -1, m_u_trap_size = -1, m_u_photo = -1;
};

}  // namespace benoit
