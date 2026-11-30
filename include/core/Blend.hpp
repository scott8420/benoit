#pragma once
// core::Blend -- s008, the fourth photo mode: BLEND / MASK. Paint where the
// fractal takes over from the photo.
//
// The photo sits on the plane in its FRAME: for the IFS and the decode, the
// frame those families draw in (1 wide, frame_h tall, at the origin); for the
// escape-time families, the orbit trap's rectangle. With the blend on, the
// photo is laid over the fractal there, see-through where the MASK says
// "fractal". So a portrait keeps its face and the fractal takes the rest.
//
// The mask is part of the view, as a recipe, not pixels: where it starts
// (all photo, all fractal, or fractal around the photo's subject -- the
// subject found as s006's auto-fit finds it) and the brush strokes painted
// on it since, in order. Each stroke is one undo step (a gesture, like a
// pan); the recipe is small, compares with ==, and saves in view.json.
//
// Mask values are "how much fractal", 0..1, on a raster kMaskSide wide.
// A stroke is a polyline in the photo's (u, v) -- u across 0..1, v down
// 0..1 -- with a radius in photo WIDTHS and a hardness: full strength
// within radius * hardness, fading smoothly to nothing at the radius. Along
// one stroke the brush does not pile up (each pixel takes the stroke's
// strongest touch), so a slow stroke and a fast one paint the same.
#include "core/Collage.hpp"
#include "core/Image.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace benoit::core {

struct View;

inline constexpr int    kMaskSide    = 512;     // the raster's width
inline constexpr double kMinBrush    = 0.005;   // radius, photo widths
inline constexpr double kMaxBrush    = 0.5;
inline constexpr std::size_t kMaxStrokePoints = 4096;

struct Stroke {
    bool  fractal  = true;    // true paints the fractal in; false paints the photo back
    float radius   = 0.06f;   // photo widths
    float hardness = 0.5f;    // 0 = all feather .. 1 = a hard edge
    std::vector<float> pts;   // u0, v0, u1, v1, ...
    bool operator==(const Stroke&) const = default;
};

enum class MaskBase { Photo, Fractal, Subject };   // Subject = fractal around the subject

struct Blend {
    bool     on   = false;
    MaskBase base = MaskBase::Subject;
    std::vector<Stroke> strokes;
    bool operator==(const Blend&) const = default;
};

const char* mask_base_name(MaskBase b);   // "Photo", "Fractal", "Around the subject"

// The raster: a = how much fractal, row-major, row 0 at the photo's top.
struct BlendMask {
    int w = 0, h = 0;
    std::vector<float> a;
    bool empty() const { return w <= 0 || h <= 0; }
    float at(int x, int y) const { return a[static_cast<std::size_t>(y) * w + x]; }
    float sample(double u, double v) const;   // bilinear, clamped
};

// The photo's frame on the plane for this view: centre, width, height.
struct Frame { double cx = 0, cy = 0, w = 1, h = 1; };
Frame photo_frame(const View& v, double aspect);   // aspect = photo h / w

// The base alone (subject: the photo's subject mask, softened; may be null
// for the other two). aspect = photo h / w.
BlendMask mask_base(MaskBase base, double aspect, const Mask* subject, int w = kMaskSide);
// One stroke painted onto m.
void paint_stroke(BlendMask& m, const Stroke& s);
// The whole recipe.
BlendMask blend_mask(const Blend& b, double aspect, const Mask* subject, int w = kMaskSide);

// The same, remembering the last answer: while a stroke grows (one point per
// pointer motion) only that stroke is painted again, onto the mask as it was
// before it. Not thread-safe; one per window.
class MaskCache {
public:
    const BlendMask& get(const Blend& b, double aspect, const Mask* subject);
private:
    Blend     m_prefix;          // all strokes but the last, as last asked
    BlendMask m_before;          // their mask
    Blend     m_full;
    BlendMask m_mask;
    double    m_aspect = -1;
    const Mask* m_subject = nullptr;
    bool      m_valid = false;
};

// The photo layer for a w x h window on `v`: premultiplied ARGB32 (cairo's
// layout), the photo where the mask says photo, transparent where it says
// fractal and outside the frame. Threaded.
void blend_layer(const View& v, int w, int h, const Image& photo, const BlendMask& m, Image& out,
                 int threads = 0);
// The layer laid over a rendered picture (both w x h) -- what export uses.
void composite(Image& base, const Image& layer);

}  // namespace benoit::core
