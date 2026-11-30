#pragma once
// Photos -- s005: the photos the orbit trap uses, loaded once and shared.
//
// The view holds only a photo's PATH (core::Trap::photo); the pixels live
// here, keyed by that path, as an immutable core::Image behind a shared_ptr.
// The CPU worker thread keeps its own reference for as long as a render
// runs, so a photo swapped mid-render can never vanish under it.
//
// Loading goes through GdkPixbuf (PNG, JPEG, WebP... whatever the system's
// loaders read), flattened onto black and scaled so the longest side is at
// most kMaxSide -- plenty for a trap that is never more than the window, and
// small enough for any GPU's texture limit.
#include "core/Image.hpp"

#include <map>
#include <memory>
#include <string>

namespace benoit {

class Photos {
public:
    static constexpr int kMaxSide = 2048;

    // The photo at `path`, loading it on first ask. nullptr if it can't be
    // read (the reason is in error(path)); a failure is remembered, not
    // retried every frame.
    std::shared_ptr<const core::Image> get(const std::string& path);
    std::string error(const std::string& path) const;
    // Forget a failure (or a photo) so the next get() tries the disk again.
    void forget(const std::string& path);

private:
    struct Entry {
        std::shared_ptr<const core::Image> image;
        std::string error;
    };
    std::map<std::string, Entry> m_cache;
};

}  // namespace benoit
