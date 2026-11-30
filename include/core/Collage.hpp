#pragma once
// core::Collage -- s006: the AUTOMATIC collage. Barnsley's theorem says the
// attractor looks like whatever the copies cover; so find the photo's subject
// and cover it with copies of the frame.
//
//   subject_mask  -- what is the subject? The background is guessed from the
//                    photo's border (its median colour), and every pixel far
//                    enough from it -- Otsu's threshold on the distances --
//                    is subject. A tree on sky, a face on a wall.
//   auto_fit      -- cover the subject with shrunken copies OF THE SUBJECT
//                    (not of the frame: the theorem wants the union of w(S)
//                    to be S). Quadtree over the subject's box, in cells of
//                    the box's shape: a cell mostly subject gets a copy (a map
//                    shrinking the box into it); a cell mostly background is
//                    dropped; one in between is split in four and asked again,
//                    down to 1/16 of the box. Upright copies -- the hand
//                    editor turns them. Thin parts (a trunk) under 1/16 of
//                    the box are lost.
//   collage_score -- the theorem's test, measured: the share of the subject
//                    inside the union of the maps' images of the subject, and
//                    the share of that union spilling onto background. Two
//                    numbers to watch while editing.
#include "core/Ifs.hpp"
#include "core/Image.hpp"

#include <cstdint>
#include <vector>

namespace benoit::core {

struct Mask {
    int w = 0, h = 0;
    std::vector<std::uint8_t> on;   // w * h, 1 = subject; row 0 at the photo's top
    bool at(int x, int y) const { return on[static_cast<std::size_t>(y) * w + x] != 0; }
    bool empty() const { return w <= 0 || h <= 0; }
};

// The subject, on a grid at most max_side cells on its longest side.
Mask subject_mask(const Image& photo, int max_side = 128);

// Copies of the frame covering the mask; at most max_maps (the biggest kept).
// Never empty: a mask with no subject gives Quarters.
std::vector<Map> auto_fit(const Mask& m, double frame_h, std::size_t max_maps = kMaxMaps);

struct CollageScore {
    double covered = 0;   // of the subject, the share inside some w(S)
    double spill   = 0;   // of the union of the w(S), the share over background
};
CollageScore collage_score(const Ifs& s, const Mask& m);

}  // namespace benoit::core
