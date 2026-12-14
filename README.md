# Benoit

A fractal workshop for GNOME. Explore the Mandelbrot and Julia sets live,
then bring in a photo (a tree, a landscape, a portrait) and turn it into a
fractal. You can also grow fractal landscapes and fly through them.

Named for Benoit Mandelbrot. gtkmm 4, C++23, MIT licence.

## What it does

**Explore.** Mandelbrot, Julia, Burning Ship, Tricorn, Multibrot³ and Newton,
drawn live on the GPU and handed to the CPU in double precision once you zoom
past what single precision can show (down to about 10¹² ×).

- Drag to pan, scroll to zoom, Shift/Ctrl + drag a box to zoom in or out
- Hover the Mandelbrot set to preview its Julia sets; right-click to open one
- Edit the palette; every move can be undone

**Fractalize a photo**, four ways:

- **Orbit trap**: the photo is woven, shrunk and twisted into every spiral
  and bulb of the set
- **IFS collage**: Barnsley's fern, a tree, Sierpinski, or your own collage
  of copies laid over the photo by hand, or auto-fitted to its subject, and
  drawn with the chaos game in the photo's colours
- **Fractal decode**: the photo rewritten as self-similar rules and rebuilt
  from plain grey; zoom in past its pixels and the rules invent new detail
- **Blend / mask**: paint where the fractal shows through, so a face keeps
  its likeness while the rest dissolves

**Landscapes.** Fractal terrain (rolling hills, ridged mountains or alien
mesas) seen from a camera you walk and fly, with sun, shadows, haze, water
and snow. Open a photo and its skyline shapes the mountains and its light
colours the world. Rain wears gullies, gathers into rivers and lakes and
falls over cliffs; clouds drift and shade the land. Shift + click to stand
a traveller, a walker or the photo's own person in the scene.

**Space.** Fictional nebulas in the manner of the Orion Nebula: hydrogen
glowing red, oxygen teal near the hot young stars that light it, dark dust
lanes in front, and a field of stars. The gas is fractal noise stirred by
domain warping, so it keeps its detail as you zoom in. Sliders for the gas,
swirl, dust, stars and light; Natural or Hubble colours, or your palette.

**Fly and export.**

- Space flies the camera on a random tour, or along keyframes you set with K
- File > Export (Ctrl+E) renders the view at any size to PNG, TIFF or JPEG,
  tiled, smoothed, with progress and Cancel
- Flights export as 16:9 H.264 video (720p, 1080p or 4K) through ffmpeg, or
  as frames
- Save your work as a `.benoit` folder (the view and a copy of the photo)

**The maths** (F9) explains each family in plain language: the rule, what
the colours mean, how a photo is woven in, and why nature needs fractals.

## Build

Fedora:

```bash
sudo dnf install gtkmm4.0-devel spdlog-devel libepoxy-devel cmake gcc-c++ ninja-build
```

Debian / Ubuntu:

```bash
sudo apt install libgtkmm-4.0-dev libspdlog-dev libepoxy-dev cmake g++ ninja-build
```

Then:

```bash
./build.sh                  # build/benoit and build/benoit_selftest
./build/benoit_selftest     # the GTK-free core, headless
./build/benoit
```

Video export needs `ffmpeg` at run time.

## Install

```bash
./install.sh                # into ~/.local, no sudo
./install.sh --system       # into /usr/local (sudo)
./install.sh --prefix DIR   # anywhere; --build builds first
./uninstall.sh              # same options; removes exactly what was installed
./uninstall.sh --purge      # also settings, recents and cache, never your work
```

## Under the hood

- `include/core/` is GTK-free and checked by `benoit_selftest`.
- `GpuView` runs the escape-time loop in a fragment shader; the threaded CPU
  renderer (`core/Render`) is the reference it is checked against and takes
  over past fp32 precision or when there is no GL.
- `core/Pifs` is a partitioned IFS (Jacquin's fractal image compression);
  decoding converges from any start by Banach's fixed-point theorem.
- `core/Collage` finds the photo's subject (border median + Otsu threshold)
  and covers it with shrunken copies by quadtree, per the collage theorem.
- `core/Flight` follows van Wijk and Nuij's smooth zoom-and-pan path between
  keyframes.
- `core/Land` builds terrain from fBm and ridged multifractal noise, with
  droplet erosion for rivers and gullies.

## Licence

MIT. See `LICENSE`.
