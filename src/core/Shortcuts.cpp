#include "core/Shortcuts.hpp"

#include <algorithm>
#include <cctype>
#include <map>

namespace benoit::core {

// ─────────────────────────────────────────────────────────────────────────────
// Accel formatting
// ─────────────────────────────────────────────────────────────────────────────
namespace {

std::string lower(const std::string& s) {
    std::string o;
    o.reserve(s.size());
    for (char c : s) o += char(std::tolower((unsigned char)c));
    return o;
}

// GTK key name -> display glyph. Single alpha keys uppercase; named keys map to a
// glyph where one reads better, otherwise the name is prettified.
std::string map_key(const std::string& key) {
    if (key.empty()) return "";
    static const std::map<std::string, std::string> named = {
        {"comma", ","},     {"period", "."},     {"question", "?"},
        {"slash", "/"},     {"minus", "\u2212"}, {"plus", "+"},
        {"equal", "="},     {"space", "Space"},
        {"Return", "Enter"},{"Escape", "Esc"},
        {"Left", "\u2190"}, {"Right", "\u2192"}, {"Up", "\u2191"}, {"Down", "\u2193"},
        {"Delete", "Del"},  {"BackSpace", "Backspace"},
        {"Page_Up", "Page Up"}, {"Page_Down", "Page Down"},
        {"KP_Add", "Keypad +"}, {"KP_Subtract", "Keypad \u2212"}, {"KP_0", "Keypad 0"},
    };
    auto it = named.find(key);
    if (it != named.end()) return it->second;
    if (key.size() == 1) {
        std::string s = key;
        s[0] = char(std::toupper((unsigned char)s[0]));
        return s;
    }
    std::string s = key;
    for (char& c : s)
        if (c == '_') c = ' ';
    return s;
}

// Split an accel into its modifier flags + bare key name. Shared by
// format_accel and any future consumer so they can't disagree.
struct Parsed { bool ctrl = false, alt = false, shift = false, super = false; std::string key; };

Parsed parse_accel(const std::string& accel) {
    Parsed p;
    std::size_t i = 0;
    while (i < accel.size()) {
        if (accel[i] == '<') {
            std::size_t j = accel.find('>', i);
            if (j == std::string::npos) break;
            const std::string ml = lower(accel.substr(i + 1, j - i - 1));
            if (ml == "ctrl" || ml == "control" || ml == "primary") p.ctrl = true;
            else if (ml == "alt" || ml == "mod1")                   p.alt = true;
            else if (ml == "shift")                                 p.shift = true;
            else if (ml == "super" || ml == "meta" || ml == "mod4") p.super = true;
            i = j + 1;
        } else {
            p.key = accel.substr(i);
            break;
        }
    }
    return p;
}

}  // namespace

std::string format_accel(const std::string& accel) {
    const Parsed p = parse_accel(accel);
    const std::string k = map_key(p.key);
    std::string out;
    auto add = [&](const std::string& s) {
        if (!out.empty()) out += "+";
        out += s;
    };
    if (p.ctrl)  add("Ctrl");
    if (p.alt)   add("Alt");
    if (p.shift) add("Shift");
    if (p.super) add("Super");
    if (!k.empty()) add(k);
    return out;
}

std::string ShortcutSpec::display_keys() const {
    if (!keys.empty()) return keys;
    std::string out;
    for (const auto& a : accels) {
        if (!out.empty()) out += "  /  ";
        out += format_accel(a);
    }
    return out;
}

// ─────────────────────────────────────────────────────────────────────────────
// The registry  (authored section [A-Z] -> row)
// ─────────────────────────────────────────────────────────────────────────────
const std::vector<ShortcutSpec>& shortcut_registry() {
    // Fields: {section, action, accels, keys, description}
    // action non-empty => wired via set_accels_for_action. keys empty => derived.
    // Deliberately small -- a seed proves the SHAPE, not a product's key set. It
    // carries one doc-only row so that half of the paradigm is exercised too.
    static const std::vector<ShortcutSpec> kReg = {
        // ── Blend (s008) ──────────────────────────────────────────────────────
        // Painting the mask, on the canvas. Doc-only: the canvas hears them.
        {"Blend", "", {}, "B", "Paint the mask (where the fractal shows through the photo) -- on / off"},
        {"Blend", "", {}, "Drag", "Paint a stroke (one undo step per stroke)"},
        {"Blend", "", {}, "X", "Swap the brush: fractal / photo"},
        {"Blend", "", {}, "[  /  ]", "Smaller / bigger brush"},
        {"Blend", "", {}, "Middle-drag", "Pan (in any mode)"},

        // ── Collage (s006) ────────────────────────────────────────────────────
        // The IFS collage editor, on the canvas. Doc-only: the canvas hears them.
        {"Collage", "", {}, "E", "Edit the collage (the IFS's copies over the photo) -- on / off"},
        {"Collage", "", {}, "Drag a copy", "Move it (one undo step per drag)"},
        {"Collage", "", {}, "Drag a corner", "Scale the selected copy"},
        {"Collage", "", {}, "Drag the round handle", "Turn the selected copy"},
        {"Collage", "", {}, "Insert", "Add a copy"},
        {"Collage", "", {}, "Delete", "Remove the selected copy"},
        {"Collage", "", {}, "F", "Flip (mirror) the selected copy"},
        {"Collage", "", {}, "Tab", "Select the next copy"},

        // ── Diagnostics ───────────────────────────────────────────────────────
        {"Diagnostics", "win.dump-registry", {"<Ctrl>d"}, "",
         "Dump the widget registry to the log"},

        // ── Drawers ───────────────────────────────────────────────────────────
        {"Drawers", "win.toggle-left-drawer",  {"F9"},        "", "How to explore (left drawer) -- open / close"},
        {"Drawers", "win.toggle-right-drawer", {"<Shift>F9"}, "", "This view (right drawer) -- open / close"},
        // Doc-only: Esc is heard by the window, and only while a drawer is open.
        {"Drawers", "", {}, "Esc", "Close the open drawer"},

        // ── Edit (s046) ───────────────────────────────────────────────────────
        // Doc-only ON PURPOSE: an accelerator would take Ctrl+Z from every text
        // box. The window hears these instead (Shell_bindings.cpp).
        {"Edit", "", {}, "Ctrl+Z", "Undo -- anywhere but a text box (which keeps its own)"},
        {"Edit", "", {}, "Ctrl+Shift+Z  /  Ctrl+Y", "Redo"},

        // ── Explore (s002) ────────────────────────────────────────────────────
        // Every one is an undoable step (core/View.hpp). The canvas hears its
        // own keys only while it has the keyboard, so they are doc-only rows;
        // Ctrl+0 is the one wired accelerator (Home from anywhere).
        {"Explore", "win.home", {"<Ctrl>0"}, "", "Home -- this family's opening view"},
        {"Explore", "", {}, "Drag", "Pan (one drag = one undo step)"},
        {"Explore", "", {}, "Shift+drag", "Draw a box; zoom so it fills the window"},
        {"Explore", "", {}, "Ctrl+drag", "Draw a box; zoom out so the view shrinks into it"},
        {"Explore", "", {}, "Esc (mid-drag)", "Cancel the pan or the box"},
        {"Explore", "", {}, "Scroll", "Zoom about the pointer"},
        {"Explore", "", {}, "Hover", "On the Mandelbrot: preview that point's Julia set (bottom-right)"},
        {"Explore", "", {}, "Right-click", "On the Mandelbrot: open the Julia set for that point"},
        {"Explore", "", {}, "Arrow keys", "Pan (canvas focused)"},
        {"Explore", "", {}, "+  /  \u2212", "Zoom in / out about the centre (canvas focused)"},
        {"Explore", "", {}, "Home", "Home (canvas focused)"},

        // ── File (s005) ───────────────────────────────────────────────────────
        // Saved work is a .benoit FOLDER: view.json + a copy of the photo.
        {"File", "win.new",     {"<Ctrl>n"},        "", "New -- an untitled view (asks first if there are unsaved changes)"},
        {"File", "win.open",    {"<Ctrl>o"},        "", "Open a .benoit bundle"},
        {"File", "win.save",    {"<Ctrl>s"},        "", "Save"},
        {"File", "win.save-as", {"<Ctrl><Shift>s"}, "", "Save as a new .benoit bundle"},
        {"File", "win.export",  {"<Ctrl>e"},        "", "Export the picture -- any size, PNG / TIFF / JPEG"},

        // ── Flight (s010) ─────────────────────────────────────────────────────
        // Doc-only: the window and the canvas hear them (not in text boxes).
        {"Flight", "", {}, "Space", "Fly the track -- or land (a random tour when there are no keys)"},
        {"Flight", "", {}, "K", "Add this view as a key"},
        {"Flight", "", {}, "Any click, drag or key", "Land the flight where it took off"},

        // ── General ───────────────────────────────────────────────────────────
        {"General", "win.shortcuts",     {"<Ctrl>question", "<Ctrl>slash"}, "",
         "Keyboard shortcuts (this window)"},
        {"General", "win.about",         {"F1"}, "", "About Benoit"},
        {"General", "win.quit",          {"<Ctrl>q"}, "", "Quit"},

        // ── Photo (s005) ──────────────────────────────────────────────────────
        {"Photo", "win.open-photo", {"<Ctrl><Shift>o"}, "", "Open a photo to weave in (the orbit trap)"},
        {"Photo", "", {}, "Drop a picture", "Drop an image file on the window: the same as Open photo"},
    };
    return kReg;
}

// ─────────────────────────────────────────────────────────────────────────────
// Collision detection
// ─────────────────────────────────────────────────────────────────────────────
std::vector<std::string> find_accel_collisions() {
    std::map<std::string, std::pair<int, bool>> seen;  // accel -> {count, any_action}
    for (const auto& s : shortcut_registry())
        for (const auto& a : s.accels) {
            auto& e = seen[a];
            e.first += 1;
            if (!s.action.empty()) e.second = true;
        }
    std::vector<std::string> out;
    for (const auto& [accel, e] : seen)
        if (e.first >= 2 && e.second) out.push_back(accel);  // std::map keeps it sorted+unique
    return out;
}

}  // namespace benoit::core
