#pragma once
// core::Bundle -- s005: saved work. A `.benoit` bundle is a FOLDER (Scott's
// choice, like Noodle's), so it opens in any file manager and nothing is
// hidden in a binary:
//
//   Seahorse.benoit/
//     view.json      the view: family, place, iterations, palette, trap
//     photo.jpg      a COPY of the trap's photo (s005), so the bundle
//                    travels whole; the original can move or vanish
//     (s006+: the mask PNG, the IFS maps, ...)
//
// GTK-free; encode and decode sit side by side so a write can't skew from
// its read (CANON: pumps at conceptual seams). Round-trip fidelity is the bar:
// every double goes out and comes back bit for bit.
//
// In memory View::trap.photo is an ABSOLUTE path. On disk it is the name
// inside the bundle ("photo.jpg"); load_bundle resolves it back. A photo that
// could not be copied (gone missing) is written as its absolute path, so the
// view still says what it was.
#include "core/View.hpp"

#include <optional>
#include <string>

namespace benoit::core {

inline constexpr int  kBundleFormat = 1;
inline constexpr char kBundleExt[]  = ".benoit";
inline constexpr char kViewFile[]   = "view.json";

// The pump. encode writes trap.photo as given; decode is tolerant (missing
// fields keep View{}'s defaults) but refuses what it cannot trust: not JSON,
// a newer format, an unknown family, a span that is not a positive number.
// A palette that breaks the invariants falls back to the built-in by name.
std::string         encode_view(const View& v);
std::optional<View> decode_view(const std::string& text, std::string* error = nullptr);

struct BundleResult {
    bool        ok = false;
    std::string error;   // why not (ok == false)
    std::string note;    // ok, but: "the photo was missing; ..."
    View        view;    // as saved / loaded, trap.photo absolute
};

// "~/x/Sea" -> "~/x/Sea.benoit"; a path already ending .benoit is kept.
std::string bundle_path(const std::string& chosen);
// A folder that looks like a bundle (has view.json).
bool is_bundle(const std::string& dir);
// The bundle's display name: "/a/Sea.benoit" -> "Sea".
std::string bundle_name(const std::string& dir);

// Write `v` into `dir` (created if need be; refused if it is a file, or a
// non-empty folder that is not a bundle). The photo is copied in (unless it
// is already there) as photo.<ext>; older photo.* files are removed. view.json
// is written to a temporary and renamed, so a failed save never leaves half a
// file where the last good one was.
BundleResult save_bundle(const std::string& dir, const View& v);
BundleResult load_bundle(const std::string& dir);

}  // namespace benoit::core
