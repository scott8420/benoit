#pragma once
// core::View + core::Document -- the explorer's state and the verbs that change
// it. GTK-free; the selftest walks every verb through the undo gate.
//
// ── the view ───────────────────────────────────────────────────────────────
// What you are looking at: the family, the centre, the SPAN (the height of the
// window in the complex plane -- height, not a pixel size, so resizing the
// window keeps the framing), the Julia constant, the iteration cap and the
// palette. It is a plain value; == is the whole of "did anything change".
//
// ── the document ───────────────────────────────────────────────────────────
// The store the journal (core/Undo.hpp) writes through. s002 has ONE record,
// the view, under id "view"; s005+ add the photo, the mask, the IFS maps as
// more records beside it, and the journal needs nothing new. The shape is
// Cairn's Stones fixture, kept: get / put by id and by value, put() counts a
// write made with the door shut (strays), a load says so (Loading).
//
// ── the verbs ──────────────────────────────────────────────────────────────
// Every user choice in the explorer is a function here that goes through
// Journal::run (or a gesture) -- the ONE DOOR -- and is listed in verbs(),
// which the selftest walks. RULES: "undo from the first write".
//   * a drag-pan is ONE step (begin at press, commit at release);
//   * wheel zooms, arrow-key pans and iteration nudges inside 1.5 s merge
//     into one step each (merge keys "zoom", "pan", "iter");
//   * a no-op (zoom already at the limit, the same palette) is not a step.
#include "core/Blend.hpp"
#include "core/Flight.hpp"
#include "core/Fractal.hpp"
#include "core/Ifs.hpp"
#include "core/Land.hpp"
#include "core/Palette.hpp"
#include "core/Space.hpp"
#include "core/Trap.hpp"
#include "core/Undo.hpp"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace benoit::core {

// Doubles run out near 1e-16 relative; a pixel must stay well above that, so
// the deepest view is about 1e12 magnification (REQUIREMENTS: no deep zoom).
inline constexpr double kMinSpan = 3e-12;
inline constexpr double kMaxSpan = 20.0;
inline constexpr int    kMinIter = 16;
inline constexpr int    kMaxIter = 20000;

// s007: how the photo's fractal code is made and read back.
inline constexpr int kDecodeBlocks[] = {4, 8, 16};   // fine .. coarse
inline constexpr int kMinDecodeIter = 0, kMaxDecodeIter = 16;
struct DecodeParams {
    int block      = 8;    // range block side, encode pixels: detail vs. paint
    int iterations = 10;   // steps from grey: few = the photo still emerging
    bool operator==(const DecodeParams&) const = default;
};

struct View {
    Family      family   = Family::Mandelbrot;
    double      cx       = -0.6;     // centre (real)
    double      cy       = 0.0;      // centre (imaginary), up is +
    double      span     = 3.0;      // window height in the plane
    double      jr       = -0.8;     // Julia constant
    double      ji       = 0.156;
    int         max_iter = 256;      // the override, used when !auto_iter
    bool        auto_iter = true;    // s003: iterations rise with magnification
    Palette     palette  = palettes().front();   // s004: the palette itself, editable
    Trap        trap;                            // s005: the photo orbit trap (trap.photo is THE photo)
    Ifs         ifs = ifs_preset("Fern", 1.0);   // s006: the maps the IFS family draws
    DecodeParams decode;                         // s007: the fractal decode (frame: ifs.frame_h)
    Blend       blend;                           // s008: the photo over the fractal, and its mask
    Track       track;                           // s010: the flight's keyframes
    Land        land;                            // s013: the landscape (centre = where the camera stands, span = its height)
    Space       space;                           // s017: the space scene (core/Space)
    bool operator==(const View&) const = default;

    double magnification() const { return 3.0 / span; }
    // What the renderer uses: auto_iterations(span) or the override.
    int iterations() const;
};

// s003 (Scott: yes). Deeper views need more iterations before the edge stops
// looking flat and black: 256 at home, ~1500 at x1e3, ~3900 at x1e6, ~10600
// at the x1e12 limit. Grows with log10(magnification)^1.5.
int auto_iterations(double span);

// The framing a family opens at (Home). Keeps the Julia constant, the
// iterations and the palette; resets centre and span.
View home_of(const View& v);
View home_of(const View& v, Family f);

// s004: the view the Julia preview draws for the point (x, y) of `v`: the
// Julia set for c = (x, y), at Julia's home framing, in v's palette, auto
// iterations. A preview, not a step -- nothing writes it to the document.
View julia_preview(const View& v, double x, double y);

// ── pixels <-> the plane (w x h window, y down on screen, up in the plane) ──
struct Pt { double x = 0, y = 0; };
Pt   to_plane(const View& v, double px, double py, int w, int h);
Pt   to_pixel(const View& v, double x, double y, int w, int h);
// Zoom by `factor` (>1 in) keeping the point under (px, py) where it is.
// The span is clamped to [kMinSpan, kMaxSpan].
View zoomed_at(View v, double px, double py, int w, int h, double factor);
// Move the picture by (dx, dy) pixels -- it follows the pointer.
View panned_by(View v, double dx, double dy, int w, int h);
// s003 box zoom. (x0,y0)-(x1,y1) is a box in window pixels, either corner
// first. IN: zoom so the whole box fills the window (centred on the box).
// OUT: zoom out so the whole window now fits into the box (the old centre
// lands on the box centre). The span is clamped as in zoomed_at. A box under
// kMinBox pixels on either side returns v unchanged -- a twitch, not a box.
inline constexpr double kMinBox = 6.0;
View boxed(View v, double x0, double y0, double x1, double y1, int w, int h, bool out);

// s003: can single precision draw this view at this many pixels high? A
// pixel must stay well above fp32's resolution where the view sits: under
// ~4e-7 x max(1, |centre|, |Julia c|) the GPU's picture goes blocky and the
// CPU (doubles) takes over. About x7500 on a 1000-px-high window.
bool fp32_can_draw(const View& v, int h_px);

// ── the store ──────────────────────────────────────────────────────────────
class Document {
public:
    using Id    = std::string;
    using Value = View;
    static inline const Id kView = "view";

    std::optional<View> get(const Id& id) const;
    void put(const Id& id, const std::optional<View>& v);

    View view() const;   // the view record (a default View if absent)

    void set_door(std::function<bool()> open) { m_door = std::move(open); }
    int  strays() const { return m_strays; }
    struct Loading {
        explicit Loading(Document& d) : m_d(d) { ++m_d.m_loading; }
        ~Loading() { --m_d.m_loading; }
        Document& m_d;
    };
    void set_on_change(std::function<void()> f) { m_changed = std::move(f); }

private:
    std::map<Id, View>     m_items;
    int                    m_strays = 0;
    int                    m_loading = 0;
    std::function<bool()>  m_door;
    std::function<void()>  m_changed;
};

using DocJournal = Journal<Document>;

namespace doc {
// Wheel / keys: zoom about a pixel. Bursts merge ("zoom").
bool zoom_at(DocJournal& j, Document& d, double px, double py, int w, int h, double factor);
// Arrow keys: nudge by pixels. Bursts merge ("pan").
bool pan_by(DocJournal& j, Document& d, double dx, double dy, int w, int h);
// A drag: begin at press, drag_to with the TOTAL offset since press (from the
// view at press, so rounding never accumulates), end at release; cancel puts
// the view back and keeps nothing.
void pan_begin(DocJournal& j, Document& d);
void pan_to(DocJournal& j, Document& d, double total_dx, double total_dy, int w, int h);
bool pan_end(DocJournal& j);
void pan_cancel(DocJournal& j);
// The family; it opens at its home framing.
bool set_family(DocJournal& j, Document& d, Family f);
// From the Mandelbrot: the Julia set for the point under (px, py).
bool julia_at(DocJournal& j, Document& d, double px, double py, int w, int h);
// Box zoom: one step per box (Shift+drag in, Ctrl+drag out).
bool zoom_to_box(DocJournal& j, Document& d, double x0, double y0, double x1, double y1,
                 int w, int h, bool out);
// The iteration override (clamped); setting it turns auto off. Nudges merge ("iter").
bool set_iterations(DocJournal& j, Document& d, int n);
// Auto iterations on / off. Turning auto off keeps the count you were seeing.
bool set_auto_iterations(DocJournal& j, Document& d, bool on);
// A built-in palette, by name (unknown -> the default). Replaces any edits.
bool set_palette(DocJournal& j, Document& d, const std::string& name);
// s005 -- the orbit trap. set_photo turns the trap on with that photo (the
// first photo is also placed on the view, as trap_here does);
// size nudges merge ("trapsize"); trap_here centres it on the view and
// sizes it to a third of the window's height.
// aspect (photo h / w, 0 = unknown) reshapes the IFS frame to the photo (s006).
bool set_photo(DocJournal& j, Document& d, const std::string& path, double aspect = 0);
bool trap_on(DocJournal& j, Document& d, bool on);
bool trap_size(DocJournal& j, Document& d, double size);
bool trap_here(DocJournal& j, Document& d);
// s006 -- the IFS maps. A preset replaces them all (keeping the frame); add
// returns the new map's index (-1 at kMaxMaps); remove never leaves none;
// set refuses a map that does not shrink, and merges per map ("map<i>"), so
// one drag of the collage editor is one step.
bool ifs_preset(DocJournal& j, Document& d, const std::string& name);
int  ifs_add_map(DocJournal& j, Document& d);
bool ifs_remove_map(DocJournal& j, Document& d, std::size_t i);
bool ifs_set_map(DocJournal& j, Document& d, std::size_t i, const Map& m, const std::string& label);
bool ifs_colour(DocJournal& j, Document& d, Ifs::Colour c);
bool ifs_flip(DocJournal& j, Document& d, std::size_t i);
// s007 -- the fractal decode. Block is one of kDecodeBlocks; iterations
// clamp to [kMinDecodeIter, kMaxDecodeIter], slider drags merge ("decodeiter").
bool decode_block(DocJournal& j, Document& d, int block);
bool decode_iterations(DocJournal& j, Document& d, int n);
// s008 -- blend / mask. blend_on lays the photo over the fractal in its
// frame; blend_base picks where the mask starts; a brush stroke is ONE step,
// like a pan: stroke_begin (turns the blend on, starts the stroke at (u, v),
// photo coordinates), stroke_to per pointer motion, stroke_end; cancel
// keeps nothing. blend_clear drops the strokes (the base stays).
bool blend_on(DocJournal& j, Document& d, bool on);
bool blend_base(DocJournal& j, Document& d, MaskBase base);
void stroke_begin(DocJournal& j, Document& d, const Stroke& brush, double u, double v);
void stroke_to(DocJournal& j, Document& d, double u, double v);
bool stroke_end(DocJournal& j);
void stroke_cancel(DocJournal& j);
bool blend_clear(DocJournal& j, Document& d);
// s010 -- the flight. add appends this view as a key (refused at kMaxKeys,
// or when it is the last key already) and returns its index (-1 refused);
// replace sets key i to this view; move swaps key i with i + dir; speed
// drags merge ("flightspeed").
int  track_add_key(DocJournal& j, Document& d);
bool track_remove_key(DocJournal& j, Document& d, std::size_t i);
bool track_replace_key(DocJournal& j, Document& d, std::size_t i);
bool track_move_key(DocJournal& j, Document& d, std::size_t i, int dir);
bool track_speed(DocJournal& j, Document& d, double speed);
bool track_loop(DocJournal& j, Document& d, bool on);
bool track_clear(DocJournal& j, Document& d);
// A random tour (random_track) in place of the keys: one step, "Random flight".
bool track_random(DocJournal& j, Document& d, std::uint64_t seed);
// s013 -- the landscape. Each control is a step; slider drags merge per
// control ("land<name>"). land_new_seed draws a new world (one step).
bool land_style(DocJournal& j, Document& d, LandStyle s);
bool land_seed(DocJournal& j, Document& d, std::uint32_t seed);
// name: rough, relief, water, snow, sun_az, sun_el, heading, pitch, haze, follow
bool land_set(DocJournal& j, Document& d, const std::string& name, double value);
bool land_photo_colours(DocJournal& j, Document& d, bool on);
// s017 -- space. Each control is a step; slider drags merge per control
// ("space<name>"). space_seed draws a new scene (one step).
bool space_seed(DocJournal& j, Document& d, std::uint32_t seed);
// name: gas, dust, stars, swirl, glow, core, twist, tilt (each 0 .. 1);
// s018: arms (2 .. 6, whole), turn (degrees, wraps)
bool space_set(DocJournal& j, Document& d, const std::string& name, double value);
bool space_colours(DocJournal& j, Document& d, SpaceColours c);
// s018: nebula, galaxy or starfield (one step; each keeps its own settings).
bool space_kind(DocJournal& j, Document& d, SpaceKind k);
// s019/s020: planets. add puts a new one where the view is centred, a third
// of its height across, and returns its index (-1 at kMaxPlanets); here
// moves planet i there. planet_set: size (its radius), atmos, rings; drags
// of a slider merge per planet and control. A drag of a planet on the
// canvas is ONE step (begin, planet_move any number of times, end; cancel
// puts it back). space_set takes sun (degrees), the light for them all.
int  planet_add(DocJournal& j, Document& d);
bool planet_remove(DocJournal& j, Document& d, std::size_t i);
bool planet_kind(DocJournal& j, Document& d, std::size_t i, PlanetKind k);
bool planet_set(DocJournal& j, Document& d, std::size_t i, const std::string& name, double value);
bool planet_moon(DocJournal& j, Document& d, std::size_t i, bool on);
bool planet_here(DocJournal& j, Document& d, std::size_t i);
void planet_drag_begin(DocJournal& j);
bool planet_move(DocJournal& j, Document& d, std::size_t i, double x, double y);
bool planet_drag_end(DocJournal& j);
void planet_drag_cancel(DocJournal& j);
// s020: a drag of a moon round its planet: moon_drag_begin, moon_move any
// number of times, then planet_drag_end (or _cancel). ONE step.
void moon_drag_begin(DocJournal& j);
bool moon_move(DocJournal& j, Document& d, std::size_t i, double x, double y);
bool space_spikes(DocJournal& j, Document& d, bool on);
// A custom gas colour (which: 0 hydrogen, 1 oxygen, 2 sulphur); it turns the
// Custom scheme on. Picks of one colour merge ("spacecustom<which>").
bool space_custom(DocJournal& j, Document& d, int which, Rgb c);
// s014 -- figures. add returns the new index (-1 at kMaxFigures); a drag of
// a figure is ONE step (begin, figure_set any number of times, end; cancel
// puts it back); size merges per figure ("figsize<i>").
int  figure_add(DocJournal& j, Document& d, const Figure& f);
void figure_drag_begin(DocJournal& j);
bool figure_set(DocJournal& j, Document& d, std::size_t i, const Figure& f);
bool figure_drag_end(DocJournal& j);
void figure_drag_cancel(DocJournal& j);
bool figure_size(DocJournal& j, Document& d, std::size_t i, double size);
bool figure_flip(DocJournal& j, Document& d, std::size_t i);
bool figure_remove(DocJournal& j, Document& d, std::size_t i);
bool figures_clear(DocJournal& j, Document& d);
// Jump the view to key i (a step: "Go to key 3").
bool track_go_to(DocJournal& j, Document& d, std::size_t i);
// s006: all the maps at once (Auto-fit); refused if they would not draw.
bool ifs_set_maps(DocJournal& j, Document& d, const std::vector<Map>& maps, const std::string& label);
// s006 ship 2: a drag of the collage editor is ONE step, like a pan: begin
// (with what it does: "Move map", "Scale map", "Turn map"), any number of
// ifs_set_map, end; cancel puts the map back and keeps nothing.
void map_drag_begin(DocJournal& j, const std::string& label);
bool map_drag_end(DocJournal& j);
void map_drag_cancel(DocJournal& j);
// s004 -- the palette editor's verbs. Slider drags and nudges merge per
// stop / per field; a colour picked is one step.
bool palette_add_stop(DocJournal& j, Document& d);
bool palette_remove_stop(DocJournal& j, Document& d, std::size_t i);
bool palette_move_stop(DocJournal& j, Document& d, std::size_t i, double t);
bool palette_stop_colour(DocJournal& j, Document& d, std::size_t i, Rgb c);
bool palette_density(DocJournal& j, Document& d, double density);
bool palette_inside(DocJournal& j, Document& d, Rgb c);
// Back to this family's home framing.
bool home(DocJournal& j, Document& d);

// The verb table the selftest gate walks (an 800 x 600 window). A verb the
// window offers and this table lacks is a gap the gate cannot see: add it here
// in the same change that adds the button.
struct Verb {
    std::string name;
    std::function<void(DocJournal&, Document&)> run;
};
const std::vector<Verb>& verbs();
}  // namespace doc

}  // namespace benoit::core
