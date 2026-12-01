#include "Photos.hpp"
#include "Log.hpp"

#include <gdkmm/pixbuf.h>
#include <glibmm/error.h>
#include <glibmm/fileutils.h>

#include <algorithm>
#include <cmath>

namespace benoit {

namespace {
std::shared_ptr<const core::Image> load(const std::string& path, std::string& err) {
    Glib::RefPtr<Gdk::Pixbuf> pb;
    try {
        pb = Gdk::Pixbuf::create_from_file(path);
    } catch (const Glib::FileError& e) {
        if (auto lg = log::get(log::Area::Shell)) lg->warn("photo: {}", e.what());
        err = "the file could not be read";
        return nullptr;
    } catch (const Glib::Error& e) {
        if (auto lg = log::get(log::Area::Shell)) lg->warn("photo: {}", e.what());
        err = "not a picture Benoit can read";
        return nullptr;
    }
    if (!pb || pb->get_width() <= 0 || pb->get_height() <= 0) { err = "not a picture"; return nullptr; }
    // s013: a phone stores the picture as the sensor saw it plus an EXIF
    // orientation tag; turn it the way the camera was held.
    if (auto turned = pb->apply_embedded_orientation()) pb = turned;
    const int w0 = pb->get_width(), h0 = pb->get_height();
    const double k = std::min(1.0, static_cast<double>(Photos::kMaxSide) / std::max(w0, h0));
    if (k < 1.0) {
        pb = pb->scale_simple(std::max(1, static_cast<int>(std::lround(w0 * k))),
                              std::max(1, static_cast<int>(std::lround(h0 * k))),
                              Gdk::InterpType::BILINEAR);
    }
    auto img = std::make_shared<core::Image>();
    img->w = pb->get_width();
    img->h = pb->get_height();
    img->px.resize(static_cast<std::size_t>(img->w) * img->h);
    const int n = pb->get_n_channels(), stride = pb->get_rowstride();
    const bool alpha = pb->get_has_alpha();
    const guint8* src = pb->get_pixels();
    for (int y = 0; y < img->h; ++y) {
        const guint8* row = src + static_cast<std::ptrdiff_t>(y) * stride;
        for (int x = 0; x < img->w; ++x) {
            const guint8* p = row + x * n;
            unsigned r = p[0], g = n >= 3 ? p[1] : p[0], b = n >= 3 ? p[2] : p[0];
            if (alpha) {   // flatten onto black
                const unsigned a = p[n - 1];
                r = (r * a + 127) / 255; g = (g * a + 127) / 255; b = (b * a + 127) / 255;
            }
            img->px[static_cast<std::size_t>(y) * img->w + x] = (r << 16) | (g << 8) | b;
        }
    }
    return img;
}
}  // namespace

std::shared_ptr<const core::Image> Photos::get(const std::string& path) {
    if (path.empty()) return nullptr;
    auto it = m_cache.find(path);
    if (it != m_cache.end()) return it->second.image;
    Entry e;
    e.image = load(path, e.error);
    if (auto lg = log::get(log::Area::Shell)) {
        if (e.image) lg->info("photo: {} ({}x{})", path, e.image->w, e.image->h);
        else         lg->warn("photo: {} -- {}", path, e.error);
    }
    return m_cache.emplace(path, std::move(e)).first->second.image;
}

std::string Photos::error(const std::string& path) const {
    auto it = m_cache.find(path);
    return it == m_cache.end() ? std::string() : it->second.error;
}

void Photos::forget(const std::string& path) { m_cache.erase(path); }

}  // namespace benoit
