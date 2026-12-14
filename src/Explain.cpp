#include "Explain.hpp"

// The text. Kept here, apart from the window code, so it reads as prose.
// Pango markup: <b>, <i>, <sup>, <sub>, <span font_family='serif' size='large'>; Unicode for the maths.

namespace benoit {

namespace {

const char* kMandelbrot =
    "<b>The Mandelbrot set</b>\n"
    "<span font_family='serif' size='large'>z → z² + c</span>\n\n"
    "Every point on the screen is a <i>complex number</i> c = x + iy: x across, "
    "y up. Start with z = 0 and apply the rule over and over:\n"
    "<span font_family='serif' size='large'>z₁ = c,  z₂ = c² + c,  z₃ = (c² + c)² + c, …</span>\n"
    "That list is the point's <i>orbit</i>. One of two things happens. The orbit "
    "stays close forever: the point is <i>in</i> the set, and it is drawn black "
    "(the palette's inside colour). Or the orbit runs away to infinity: once |z| "
    "passes 2 it never comes back.\n\n"
    "Squaring a complex number squares its size and doubles its angle. That is the "
    "whole engine: a stretch and a twist, then a shift by c, repeated.\n\n"
    "<b>The colours</b> count how fast a point escapes. Benoit uses the smooth "
    "count\n<span font_family='serif' size='large'>μ = n + 1 − log₂(log |zₙ|)</span>\nwhich turns the whole number of "
    "steps n into a continuous one, so the bands blend instead of stepping. The "
    "palette runs through its colours as μ climbs; <i>Bands</i> in the palette "
    "editor sets how fast.\n\n"
    "<b>The shapes.</b> The big black heart is the <i>main cardioid</i>: orbits "
    "there settle onto a single point. The round bulb to its left: orbits that "
    "settle into a 2-cycle, bouncing between two values. The biggest bulbs on top "
    "and bottom are 3-cycles, and every smaller bulb is a longer cycle still.\n\n"
    "<b>Mandelbrot and Julia.</b> Each point c of this picture has a Julia set of "
    "its own: hover to preview it (bottom right), right-click to open it.\n\n";

const char* kJulia =
    "<b>Julia sets</b>\n"
    "<span font_family='serif' size='large'>z → z² + c,  with c fixed</span>\n\n"
    "The Mandelbrot's rule, turned round. Now c is one fixed number (it is in the "
    "readout), and each point on the screen is where z <i>starts</i>. Points whose "
    "orbit stays bounded form the filled Julia set, drawn black; the colours "
    "outside count how fast the rest escape, exactly as in the Mandelbrot.\n\n"
    "<b>The Mandelbrot set is the map of all Julia sets.</b> If c is inside the "
    "Mandelbrot set, its Julia set is one connected piece. If c is outside, the "
    "Julia set shatters into dust: infinitely many separate specks. Near the "
    "Mandelbrot's edge they are richest, and they echo it: at certain points of "
    "the edge, Tan Lei proved (1990) that the Mandelbrot set and that point's "
    "Julia set look alike close up.\n\n"
    "Named for Gaston Julia, who studied them in 1918 with pen and paper; nobody "
    "saw one drawn until computers, sixty years later.\n\n";

const char* kBurningShip =
    "<b>The Burning Ship</b>\n"
    "<span font_family='serif' size='large'>z → (|Re z| + i |Im z|)² + c</span>\n\n"
    "The Mandelbrot's rule with one change: before squaring, fold z into the "
    "upper-right quarter of the plane by taking the absolute value of both its "
    "parts. The fold breaks the smooth twist, and the picture turns jagged: masts, "
    "rigging and flames. Found by Michael Michelitsch and Otto Rössler in 1992. "
    "Benoit flips it so the ship sails upright.\n\n"
    "The colours, the black inside and the smooth count are as in the "
    "Mandelbrot.\n\n";

const char* kTricorn =
    "<b>The Tricorn</b>  (the Mandelbar)\n"
    "<span font_family='serif' size='large'>z → z̄² + c</span>\n\n"
    "z̄ is the <i>conjugate</i> of z: z mirrored across the horizontal axis (the "
    "sign of its imaginary part flipped). Mirroring before each squaring makes the "
    "twist go back and forth, and the set grows three corners instead of the "
    "Mandelbrot's heart: three-fold symmetry, like a three-cornered hat.\n\n"
    "The colours are as in the Mandelbrot.\n\n";

const char* kMultibrot =
    "<b>The Multibrot³</b>\n"
    "<span font_family='serif' size='large'>z → z³ + c</span>\n\n"
    "Cube instead of square. Cubing triples the angle where squaring doubles it, "
    "and the family has a rule: z<sup>d</sup> + c has d − 1 fold symmetry. So the "
    "square (d = 2) has one, a mirror; the cube has two, and the set looks the "
    "same turned half way round. The smooth count uses log base 3 instead of 2, "
    "because each step now cubes the size.\n\n";

const char* kNewton =
    "<b>Newton's fractal</b>\n"
    "<span font_family='serif' size='large'>z → z − (z³ − 1) / 3z²</span>\n\n"
    "Not an escape at all. Newton's method is the schoolbook way to solve an "
    "equation: guess, follow the tangent line down to where it crosses zero, "
    "guess again from there, repeat. The equation here is z³ = 1, which has three "
    "answers, the cube roots of 1:\n"
    "<span font_family='serif' size='large'>1,  −½ + (√3/2) i,  −½ − (√3/2) i</span>\n"
    "Start Newton's method from any point of the screen and it lands on one of "
    "them. <b>The colour says which root</b> (three colours a third of the way "
    "round the palette), and <b>how dark says how long</b> it took.\n\n"
    "The surprise is the borders. Wherever two colours meet, the third is there "
    "too: every point of the boundary touches all three basins, so the boundary "
    "has to be infinitely crinkled. Arthur Cayley asked in 1879 what these regions "
    "look like, and could not say. The answer needed a computer.\n\n";

const char* kIfs =
    "<b>Iterated function systems</b>\n"
    "<span font_family='serif' size='large'>x′ = a x + b y + e\n"
    "y′ = c x + d y + f</span>\n\n"
    "Each of those is an <i>affine map</i>: it turns, stretches, squashes, mirrors "
    "and moves a shape. Think of a photocopier set to shrink. An IFS is a few such "
    "maps used together.\n\n"
    "<b>The chaos game.</b> Start anywhere. Pick one of the maps at random, apply "
    "it, plot the point; repeat millions of times. The points settle onto the "
    "<i>attractor</i>: the one shape that is exactly made of its own shrunken "
    "copies, one copy per map. Every map must shrink, so the copies are smaller "
    "than the whole and it all converges (John Hutchinson, 1981). A map is picked "
    "in proportion to how much area it keeps, |ad − bc|, so every part fills "
    "evenly; a pixel's brightness is the log of how many points landed on it.\n\n"
    "<b>Barnsley's fern</b> is four maps, 24 numbers. One flattens everything to "
    "a line: the stem. One makes the whole fern a slightly smaller, slightly "
    "turned copy of itself: the fern above its lowest leaves. Two make those "
    "lowest leaves, left and right. That is all the fern there is.\n\n"
    "<b>The collage theorem</b> (Michael Barnsley, mid-1980s): cover a picture with "
    "shrunken copies of itself, and the closer the cover, the closer the attractor "
    "is to the picture. That is how Benoit fractalizes a photo: lay copies of the "
    "frame over the subject until they cover it, and colour each point from the "
    "photo where it lands. <i>Quarters</i> tiles the frame exactly, so its "
    "attractor is the photo itself; move the copies and it becomes a picture of "
    "the photo made of the photo.\n\n";

const char* kDecode =
    "<b>Fractal decode: a photo stored as rules</b>\n"
    "<span font_family='serif' size='large'>R ≈ s · turn(shrink(D)) + o</span>\n\n"
    "Cut the photo into small square <i>range blocks</i> R. For each one, search the "
    "photo for a <i>domain block</i> D twice as big that, shrunk to half size, turned "
    "or mirrored one of 8 ways, then dimmed by a contrast s and brightened by an "
    "offset o, looks most like R. Keep only where D is, which way it turns, s and o. "
    "Those numbers are the whole photo; the pixels are thrown away. "
    "(Arnaud Jacquin, 1990: <i>partitioned iterated function systems</i>.)\n\n"
    "<b>Drawing it back.</b> Start from plain grey. Fill every range block from its "
    "domain block, shrunk, turned, dimmed. Do it again on the result, and again. "
    "Every rule shrinks and |s| &lt; 1, so the whole step is a <i>contraction</i>: "
    "any two pictures come closer each time. Banach's fixed-point theorem (1922) "
    "says a contraction has exactly one picture it leaves unchanged, and repeating "
    "it from <i>anywhere</i> lands there. That picture is the photo, near enough. "
    "Set Steps to 0, 1, 2 and watch it surface from the grey.\n\n"
    "<b>Any size.</b> The rules don't mention pixels, only blocks and their "
    "positions, so they can be run on a canvas of any size. Zoom in past the "
    "camera's pixels and the decode doesn't blur: it keeps applying the rules, "
    "and the photo grows detail it never had, made of copies of itself. "
    "<i>Fine</i> blocks keep the likeness; <i>Coarse</i> blocks leave more to the "
    "rules and invent more.\n\n";

const char* kSpace =
    "<b>Space: an emission nebula</b>\n"
    "<span font_family='serif' size='large'>p′ = p + w · fBm(p + w · fBm(p))</span>\n\n"
    "A nebula like Orion's is a cloud of hydrogen lit from inside by a few hot young "
    "stars. Their ultraviolet light strips the atoms, and as the electrons fall back "
    "each element glows in its own colour: hydrogen-alpha red over the whole cloud, "
    "oxygen teal-green close to the stars where the light is fiercest, sulphur deep "
    "red at the fringes. Cold dust in front blocks the glow and reddens it, making "
    "the dark lanes; where starlight catches a dust edge it shines brown-orange.\n\n"
    "<b>The gas</b> is the landscape's fractal noise (fBm, and the ridged multifractal "
    "for the filaments) with one more trick, <i>domain warping</i>: the point is moved "
    "by noise before the noise is read, twice over, the way a fluid stirs smoke into "
    "streamers. <i>Swirl</i> is how far it moves. Turbulent gas really is fractal: "
    "its clouds have a dimension of about 2.3–2.4 at every scale astronomers can see.\n\n"
    "<b>Zooming in</b> adds octaves finer than a pixel, so the gas never goes blurry, "
    "and fainter stars come out of the dark. Star counts follow a power law: every "
    "step fainter there are about four times as many.\n\n"
    "<b>Colours.</b> <i>Natural</i> is roughly what the eye would see. <i>Hubble</i> is "
    "the mapping made famous by the Pillars of Creation: sulphur shown red, hydrogen "
    "green-gold, oxygen blue, so the chemistry can be read off the picture. "
    "Astronomers choose these false colours freely, and so can you: the other schemes "
    "(Ember, Ice, Rose, Emerald, Mono) and <i>Custom</i> give each gas a colour of your "
    "choosing.\n\n"
    "<b>Galaxies.</b> A spiral's arms are not fixed things but <i>density waves</i> "
    "(Lin and Shu, 1964): a traffic jam that stars and gas move through. Gas piles up "
    "there, so new stars are born along the arms, blue and short-lived, with pink knots "
    "where they light their hydrogen and dust on the inner edge where the gas is "
    "squeezed first. Each arm is a <i>logarithmic spiral</i>, θ = ln r / tan φ, the "
    "curve of the nautilus shell: it looks the same at every scale, turned. φ, the "
    "pitch, is <i>Twist</i>. The old stars sit in the yellow bulge at the centre.\n\n"
    "<b>The Milky Way</b> is our own galaxy seen from inside its disc: a band of the "
    "light of billions of stars too faint to see one by one, split by the Great Rift, "
    "dust between us and the centre. The faint smudges beyond it are other galaxies.\n\n"
    "<b>Planets.</b> A planet's surface is fractal noise too, but in three dimensions, "
    "read on the sphere, so continents and storms wrap round it without a seam. "
    "Light falls as the cosine of the angle to the sun (Lambert's law), which gives "
    "the soft terminator between day and night; water and ice add a glint where "
    "the sun reflects towards you. Air scatters blue light most (Rayleigh), so an "
    "ocean world wears a blue rim, brightest on the sunward side. Rings are a thin "
    "disc of ice seen at a tilt: the near half crosses in front of the planet. "
    "With several planets, size stands in for distance: the bigger ones are "
    "nearer and pass in front. Drag a planet, or its moon, to move it.\n\n";

const char* kLand =
    "<b>Landscape: fractal terrain</b>\n"
    "<span font_family='serif' size='large'>h(x) = Σ gᵏ · noise(2ᵏ x)</span>\n\n"
    "Real mountains are rough at every scale: a ridge has smaller ridges on it, and "
    "those have smaller ones still. Mandelbrot modelled this with <i>fractional "
    "Brownian motion</i>: add up smooth random bumps, each octave twice as fine and "
    "g times as tall as the last. g is the <i>roughness</i>. Near ½ gives gentle "
    "downs; nearer 1 gives craggy rock, because the small scales count almost as "
    "much as the big ones. The fractal dimension of the surface is 3 + log₂ g.\n\n"
    "<b>Ridged.</b> Ken Musgrave's <i>ridged multifractal</i> takes 1 − |noise|, "
    "squared, so ridges form where the noise crosses zero. Each octave is also "
    "weighted by the one before, so crests stay sharp and valleys stay smooth, the "
    "way erosion leaves them. <i>Alien</i> cuts that land into terraces, giving "
    "mesas and cliffs. Loren Carpenter grew a planet like this for the Genesis "
    "sequence of <i>Star Trek II</i> (1982).\n\n"
    "<b>Seeing it.</b> Each pixel sends a ray from the camera and marches it until it "
    "meets the ground. The ground is shaded by the sun, with a shadow ray towards "
    "it. Then the air is laid over the distance, thicker low down. That haze is what "
    "makes far hills look far. Water is a mirror held at the water level.\n\n"
    "<b>The photo as a reference.</b> Benoit finds the photo's skyline, the line "
    "where sky gives way to land, and raises a range of mountains in front of Home. "
    "Their crests stand where the photo's do. The sky, haze, rock and grass take the "
    "photo's colours. Every detail is the fractal's own.\n\n"
    "<b>People.</b> Shift+click the land to stand a figure there: one Benoit draws, "
    "or the photo's own person. That person is cut out where it differs from the "
    "photo's background, then coloured from the photo's fractal decode, so it is "
    "rebuilt from its own rules rather than pasted in. A figure is a card that always "
    "faces you. The sun lights it, the hills can shade it, and it casts its own "
    "shadow, which is its outline seen from the sun. It sits in the same haze as the "
    "land behind it, which is what makes it look as if it is really standing there.\n\n"
    "<b>Rain.</b> Noise alone makes mountains no water has touched. <i>Erosion</i> "
    "lets raindrops fall all over the land. Each one runs downhill, picks up soil "
    "while it speeds up, and drops it where it slows. Gullies cut down the slopes and "
    "fans of soil spread across the valley floors. <i>Rivers</i> follow the rain "
    "that falls everywhere on its way down. A flood fill from the sea gives every "
    "place the way its water leaves. Hollows fill into lakes, and a deep basin cuts "
    "a gorge out through its lowest pass. Where enough water has gathered, a stream "
    "is cut into the land. Its course is a fractal too: the branching of a river "
    "system looks the same at every size, as Mandelbrot noted. Where a stream runs "
    "steeply it falls in steps, so you get pools and waterfalls, with spray over "
    "their feet.\n\n"
    "<b>Clouds.</b> A second fractal, laid over the sky at about the height of the "
    "peaks, gives heaps of cumulus: flat bottoms and billowing tops. A ray passing "
    "through one adds up the light the cloud scatters toward you, and how much sun "
    "reaches each point inside it. The same clouds cast their shadows on the land.\n\n"
    "<b>Flying.</b> Over the land a key also remembers which way the camera looks. "
    "The flight is one smooth curve through the keys in time, so it flies "
    "<i>through</i> each key rather than stopping at it. The camera banks into its "
    "turns, climbs early for the ground ahead, and the clouds drift with the wind. "
    "<i>Surprise me</i> flies a circuit from Home that looks for the valleys and "
    "rivers, skimming low and then climbing high.\n\n";

const char* kTrap =
    "<b>Weaving in a photo: the orbit trap</b>\n\n"
    "An orbit visits a string of points z₁, z₂, z₃, … Lay the photo on the plane as "
    "a rectangle: the <i>trap</i>. The first time a point's orbit lands inside it, "
    "the point takes the photo's colour where it landed. Near a spiral every orbit "
    "spirals too, so the photo is copied, shrunk and turned through every spiral, "
    "again at every scale. Points whose orbit never lands keep the palette's "
    "colour. (The photo button; <i>Trap here</i> puts it where you are looking.)\n\n";

const char* kChaos =
    "<b>Chaos lives at the edge</b>\n\n"
    "Take two points a hair apart near the edge of the Mandelbrot set. One may stay "
    "bounded forever; the other may escape after ten thousand steps. Deep inside, "
    "neighbours do the same thing; far outside, both rush away. Only at the "
    "boundary does a tiny difference in where you start decide everything. That is "
    "<i>sensitive dependence on initial conditions</i>, the butterfly effect. "
    "Edward Lorenz found it in 1961 when he typed 0.506 for 0.506127 into a weather "
    "model and got a completely different forecast. It is why the weather can't "
    "be forecast more than a couple of weeks ahead: no measurement is exact.\n\n"
    "z² + c is about the simplest chaos there is. Along the horizontal axis it is "
    "the same as the <i>logistic map</i> x → r x (1 − x), the textbook model of a "
    "population that grows until it runs short of food. Follow the axis left from "
    "the heart through the bulbs: cycles of 1, 2, 4, 8, … steps, each bulb about "
    "4.669 times smaller than the last (<i>Feigenbaum's constant</i>), until chaos "
    "at c ≈ −1.401155. The same 4.669 turns up in dripping taps, turbulence and "
    "heart rhythms.\n\n"
    "Zoom anywhere on the edge and you never reach the bottom. The boundary is so "
    "crumpled that its fractal dimension is 2 (Mitsuhiro Shishikura, 1998): a curve "
    "as thick as an area.\n\n";

const char* kNature =
    "<b>Why nature needs fractals</b>\n\n"
    "Euclid's shapes are smooth: zoom into a circle and it flattens to a line. "
    "Nature doesn't. “Clouds are not spheres, mountains are not cones, coastlines "
    "are not circles, and bark is not smooth, nor does lightning travel in a "
    "straight line.” (Benoit Mandelbrot, <i>The Fractal Geometry of Nature</i>, "
    "1982.)\n\n"
    "<b>How long is the coast of Britain?</b> (Mandelbrot, 1967.) Measure with a "
    "100 km ruler, then a 10 km one: the shorter ruler follows more bays and "
    "headlands, and the coast comes out longer. Shorter still, longer still; the "
    "length has no answer. What does have one is <i>how fast</i> it grows: shrink "
    "the ruler by s and the length grows by s<sup>D − 1</sup>. D is the "
    "<i>fractal dimension</i>: 1 for a smooth curve, 2 for a filled area, about "
    "1.25 for Britain's west coast.\n\n"
    "<b>Copies of itself.</b> The Sierpinski triangle is 3 copies of itself at half "
    "size, so 3 = 2<sup>D</sup> and D = log 3 / log 2 ≈ 1.585. A fern's frond is a "
    "small fern; a branch is a small tree; a tributary is a small river. Your "
    "lungs branch about 23 times to fold some 70 m² of surface into your chest, "
    "and your blood vessels branch until they reach every cell. Growth that "
    "repeats one rule at every size makes a fractal, which is why four maps can "
    "draw a fern, and why living things are built by rules, not blueprints.\n";

}  // namespace

std::string maths_markup(core::Family f) {
    std::string s;
    switch (f) {
    case core::Family::Mandelbrot:  s = kMandelbrot;  break;
    case core::Family::Julia:       s = kJulia;       break;
    case core::Family::BurningShip: s = kBurningShip; break;
    case core::Family::Tricorn:     s = kTricorn;     break;
    case core::Family::Multibrot3:  s = kMultibrot;   break;
    case core::Family::Newton:      s = kNewton;      break;
    case core::Family::Ifs:         s = kIfs;         break;
    case core::Family::Decode:      s = kDecode;      break;
    case core::Family::Landscape:   s = kLand;        break;
    case core::Family::Space:       s = kSpace;       break;
    }
    if (f != core::Family::Ifs && f != core::Family::Newton && f != core::Family::Decode &&
        f != core::Family::Landscape && f != core::Family::Space) s += kTrap;
    s += kChaos;
    s += kNature;
    return s;
}

}  // namespace benoit
