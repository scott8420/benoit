#include "GpuView.hpp"
#include "Log.hpp"
#include "Registry.hpp"
#include "core/Palette.hpp"

#include <epoxy/gl.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace benoit {

namespace {
constexpr int kPalTexels = 1024;

// The shader body, shared by desktop GL (330 core) and GLES (300 es); only the
// header differs. It mirrors core::escape (Fractal.cpp) line for line: same
// cardioid / bulb shortcut, same bailout, same smooth count, Burning Ship's
// fold and conjugate -- and core::Palette::shade's sqrt(mu) * 0.125.
const char* kVertBody = R"GLSL(
out vec2 v_unused;
void main() {
    // One triangle that covers the viewport; no vertex buffer needed.
    vec2 p = vec2((gl_VertexID == 1) ? 3.0 : -1.0, (gl_VertexID == 2) ? 3.0 : -1.0);
    v_unused = p;
    gl_Position = vec4(p, 0.0, 1.0);
}
)GLSL";

const char* kFragBody = R"GLSL(
in vec2 v_unused;
out vec4 frag;
uniform vec2  u_centre;   // view centre in the plane
uniform float u_scale;    // plane units per framebuffer pixel
uniform vec2  u_size;     // framebuffer size, pixels
uniform vec2  u_julia;
uniform int   u_iter;
uniform int   u_family;   // core::Family: 0 Mandelbrot, 1 Julia, 2 Burning Ship,
                          // 3 Tricorn, 4 Multibrot3, 5 Newton
uniform vec3  u_inside;
uniform sampler2D u_pal;  // kPalTexels x 1, wraps

const float kBailout2 = 65536.0;

bool in_main_bulbs(vec2 c) {
    float xq = c.x - 0.25;
    float q  = xq * xq + c.y * c.y;
    if (q * (q + xq) <= 0.25 * c.y * c.y) return true;
    float xb = c.x + 1.0;
    return xb * xb + c.y * c.y <= 0.0625;
}

const vec2 kRoots[3] = vec2[3](vec2(1.0, 0.0), vec2(-0.5, 0.8660254), vec2(-0.5, -0.8660254));

// core::newton + core::colour_at's Newton branch.
vec3 newton(vec2 z) {
    const float kTol = 1e-6;
    for (int n = 0; n < u_iter; ++n) {
        vec2 z2 = vec2(z.x * z.x - z.y * z.y, 2.0 * z.x * z.y);
        vec2 z3 = vec2(z2.x * z.x - z2.y * z.y, z2.x * z.y + z2.y * z.x);
        vec2 num = vec2(2.0 * z3.x + 1.0, 2.0 * z3.y);
        vec2 den = 3.0 * z2;
        float dd = dot(den, den);
        if (dd < 1e-30) return u_inside;
        z = vec2(num.x * den.x + num.y * den.y, num.y * den.x - num.x * den.y) / dd;
        for (int k = 0; k < 3; ++k) {
            vec2 e = z - kRoots[k];
            float d = dot(e, e);
            if (d < kTol) {
                float f = d > 0.0 ? log2(log(d) / log(kTol)) : 1.0;
                float sn = max(float(n) + 1.0 - f, 0.0);
                vec3 base = texture(u_pal, vec2(fract(float(k) / 3.0 + 0.1), 0.5)).rgb;
                return base * clamp(1.0 - 0.045 * sn, 0.2, 1.0);
            }
        }
    }
    return u_inside;
}

void main() {
    // gl_FragCoord is the pixel centre, y up -- the plane's y is up too.
    vec2 off = (gl_FragCoord.xy - 0.5 * u_size) * u_scale;
    vec2 p = u_centre + off;
    if (u_family == 5) { frag = vec4(newton(p), 1.0); return; }
    vec2 z = vec2(0.0), c = p;
    if (u_family == 1)      { z = p; c = u_julia; }
    else if (u_family == 2) { c = vec2(p.x, -p.y); }
    else if (u_family == 0 && in_main_bulbs(p)) { frag = vec4(u_inside, 1.0); return; }
    bool fold  = (u_family == 2);
    bool conj  = (u_family == 3);
    bool cubic = (u_family == 4);
    float lnd = log(cubic ? 3.0 : 2.0);
    for (int n = 0; n < u_iter; ++n) {
        if (fold) z = abs(z);
        if (conj) z.y = -z.y;
        if (cubic) z = vec2(z.x * (z.x * z.x - 3.0 * z.y * z.y), z.y * (3.0 * z.x * z.x - z.y * z.y)) + c;
        else       z = vec2(z.x * z.x - z.y * z.y, 2.0 * z.x * z.y) + c;
        float r2 = dot(z, z);
        if (r2 > kBailout2) {
            float mu = max(float(n) + 1.0 - log(0.5 * log(r2)) / lnd, 0.0);
            float t = fract(sqrt(mu) * 0.125);
            frag = vec4(texture(u_pal, vec2(t, 0.5)).rgb, 1.0);
            return;
        }
    }
    frag = vec4(u_inside, 1.0);
}
)GLSL";

unsigned compile(unsigned type, const std::string& src, std::string& err) {
    const unsigned s = glCreateShader(type);
    const char* p = src.c_str();
    glShaderSource(s, 1, &p, nullptr);
    glCompileShader(s);
    int ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[2048] = {};
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        err = log;
        glDeleteShader(s);
        return 0;
    }
    return s;
}
}  // namespace

GpuView::GpuView(std::function<core::View()> source, const std::string& name)
    : m_source(std::move(source)) {
    set_name(name);
    registry::add(name, this);
    set_hexpand(true);
    set_vexpand(true);
    set_auto_render(false);                 // we draw when the view changes
    set_has_depth_buffer(false);
    set_required_version(3, 2);
    signal_realize().connect(sigc::mem_fun(*this, &GpuView::on_gl_realize), false);
    signal_unrealize().connect(sigc::mem_fun(*this, &GpuView::on_gl_unrealize), false);
    signal_render().connect(sigc::mem_fun(*this, &GpuView::on_gl_render), false);
}

GpuView::~GpuView() { registry::remove(this); }

bool GpuView::gpu_can_draw(const core::View& v, int h_px) { return core::fp32_can_draw(v, h_px); }

void GpuView::on_gl_realize() {
    make_current();
    const auto finish = [this](bool ok, const std::string& why) {
        m_ok = ok;
        m_describe = why;
        if (auto lg = log::get(log::Area::Shell))
            lg->info("gpu: {} -- {}", ok ? "ready" : "off, the CPU draws", why);
        if (m_on_ready) m_on_ready(ok);
    };
    if (has_error()) {
        try { throw_if_error(); } catch (const Glib::Error& e) { finish(false, e.what()); return; }
        finish(false, "GL context error");
        return;
    }
    const bool es = !epoxy_is_desktop_gl();
    const std::string head = es ? "#version 300 es\nprecision highp float;\nprecision highp int;\n"
                                : "#version 330 core\n";
    std::string err;
    const unsigned vs = compile(GL_VERTEX_SHADER, head + kVertBody, err);
    const unsigned fs = vs ? compile(GL_FRAGMENT_SHADER, head + kFragBody, err) : 0;
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        finish(false, "shader did not compile: " + err);
        return;
    }
    m_prog = glCreateProgram();
    glAttachShader(m_prog, vs);
    glAttachShader(m_prog, fs);
    glLinkProgram(m_prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    int linked = 0;
    glGetProgramiv(m_prog, GL_LINK_STATUS, &linked);
    if (!linked) {
        char log[2048] = {};
        glGetProgramInfoLog(m_prog, sizeof log, nullptr, log);
        glDeleteProgram(m_prog);
        m_prog = 0;
        finish(false, std::string("shader did not link: ") + log);
        return;
    }
    m_u_centre = glGetUniformLocation(m_prog, "u_centre");
    m_u_scale  = glGetUniformLocation(m_prog, "u_scale");
    m_u_size   = glGetUniformLocation(m_prog, "u_size");
    m_u_julia  = glGetUniformLocation(m_prog, "u_julia");
    m_u_iter   = glGetUniformLocation(m_prog, "u_iter");
    m_u_family = glGetUniformLocation(m_prog, "u_family");
    m_u_inside = glGetUniformLocation(m_prog, "u_inside");
    m_u_pal    = glGetUniformLocation(m_prog, "u_pal");
    glGenVertexArrays(1, &m_vao);
    glGenTextures(1, &m_tex);
    glBindTexture(GL_TEXTURE_2D, m_tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_REPEAT);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    m_palette_up.clear();

    const char* ver = reinterpret_cast<const char*>(glGetString(GL_VERSION));
    const char* ren = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
    std::string v = ver ? ver : "?";
    if (v.rfind("OpenGL", 0) != 0) v = "OpenGL " + v;   // desktop GL's string is just the number
    finish(true, v + " -- " + (ren ? ren : "?"));
}

void GpuView::on_gl_unrealize() {
    make_current();
    if (has_error()) return;
    if (m_tex)  glDeleteTextures(1, &m_tex);
    if (m_vao)  glDeleteVertexArrays(1, &m_vao);
    if (m_prog) glDeleteProgram(m_prog);
    m_tex = m_vao = m_prog = 0;
    m_ok = false;
}

void GpuView::upload_palette(const std::string& name) {
    const core::Palette& pal = core::palette_named(name);
    std::vector<unsigned char> rgb(kPalTexels * 3);
    for (int i = 0; i < kPalTexels; ++i) {
        // Texel centres, so linear filtering between texels reproduces at(t).
        const core::Rgb c = pal.at((i + 0.5) / kPalTexels);
        rgb[i * 3 + 0] = c.r;
        rgb[i * 3 + 1] = c.g;
        rgb[i * 3 + 2] = c.b;
    }
    glBindTexture(GL_TEXTURE_2D, m_tex);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGB8, kPalTexels, 1, 0, GL_RGB, GL_UNSIGNED_BYTE, rgb.data());
    m_palette_up = pal.name;
}

bool GpuView::on_gl_render(const Glib::RefPtr<Gdk::GLContext>&) {
    if (!m_ok) {
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        return true;
    }
    const core::View v = m_source();
    if (m_palette_up != core::palette_named(v.palette).name) upload_palette(v.palette);

    // Framebuffer pixels (HiDPI: the GL area's buffer is scale x the widget).
    const int sf = std::max(get_scale_factor(), 1);
    const int fw = get_width() * sf, fh = get_height() * sf;
    const core::Rgb in = core::palette_named(v.palette).inside;

    glViewport(0, 0, fw, fh);
    glUseProgram(m_prog);
    glUniform2f(m_u_centre, static_cast<float>(v.cx), static_cast<float>(v.cy));
    glUniform1f(m_u_scale, static_cast<float>(v.span / std::max(fh, 1)));
    glUniform2f(m_u_size, static_cast<float>(fw), static_cast<float>(fh));
    glUniform2f(m_u_julia, static_cast<float>(v.jr), static_cast<float>(v.ji));
    glUniform1i(m_u_iter, v.iterations());
    glUniform1i(m_u_family, static_cast<int>(v.family));   // the enum IS the index
    glUniform3f(m_u_inside, in.r / 255.f, in.g / 255.f, in.b / 255.f);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_tex);
    glUniform1i(m_u_pal, 0);
    glBindVertexArray(m_vao);
    glDrawArrays(GL_TRIANGLES, 0, 3);
    glBindVertexArray(0);
    glUseProgram(0);
    return true;
}

}  // namespace benoit
