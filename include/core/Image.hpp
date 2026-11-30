#pragma once
// core::Image -- an RGB24 picture: packed 0x00RRGGBB per pixel, row-major,
// stride = w. Cairo's RGB24 layout, so the window paints it without a
// convert. The renderer writes them; s005: a loaded photo is one too.
#include <cstdint>
#include <vector>

namespace benoit::core {

struct Image {
    int                        w = 0, h = 0;
    std::vector<std::uint32_t> px;   // w * h, 0x00RRGGBB
    std::uint32_t at(int x, int y) const { return px[static_cast<std::size_t>(y) * w + x]; }
    bool empty() const { return w <= 0 || h <= 0 || px.empty(); }
};

}  // namespace benoit::core
