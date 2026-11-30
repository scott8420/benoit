#pragma once
// Explain -- s006: "The maths", in the left drawer. Scott: "maybe we should
// have a math explanation and some understanding of what these are ... also
// the look into chaos and why we need fractals to explain nature."
//
// One page per family (the rule, what the colours mean, where it comes
// from), then the pages every family shares: how a photo is woven in, chaos
// at the edge, and why nature needs fractals. Pango markup, plain language,
// the maths shown -- for someone curious, not a textbook.
#include "core/Fractal.hpp"

#include <string>

namespace benoit {

// The whole drawer page for this family, as Pango markup.
std::string maths_markup(core::Family f);

}  // namespace benoit
