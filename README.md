# Benoit

A fractal workshop for GNOME: explore Mandelbrot and Julia sets live, then
bring in a photo -- a tree, a landscape, a portrait -- and fractalize it with
orbit traps, IFS collage (Barnsley's collage theorem and the chaos game) or a
fractal-decode rebuild, masking where the fractal takes over.

Named for Benoit Mandelbrot. gtkmm 4 / C++23, started from the Cairn seed.

**Status:** s016 -- the explorer: Mandelbrot, Julia, Burning Ship, Tricorn,
Multibrot³ and Newton, drawn live on the GPU (the CPU past single
precision). Drag to pan, scroll to zoom, Shift/Ctrl+drag a box to zoom in/out,
hover the Mandelbrot to preview its Julia sets, right-click to open one, edit
the palette; every move undoable. s005: open or drop a photo and weave it
into the spirals with an orbit trap; save your work as a `.benoit` folder
(the view and a copy of the photo). s006: the IFS family (Barnsley's fern,
a tree, Sierpinski) drawn with the chaos game and coloured from the photo; a
collage editor to lay the copies over the photo by hand, or auto-fit them to
its subject; and "The maths" in the F9 drawer. s007: fractal decode -- the
photo rewritten as self-similar rules and drawn back from grey; zoom in past
its pixels and the rules invent the detail. s008: blend / mask -- lay the
photo over the fractal and paint where the fractal shows through; a face
keeps its likeness while the rest dissolves. s009: File > Export (Ctrl+E)
renders the view at any size -- tiled, with progress and Cancel -- to PNG,
TIFF or JPEG. s010: Space flies the camera around the fractal -- a random
tour of the edge, in, out and about, or keys you set with K -- and the
flight exports as a video (with ffmpeg) or frames. s011: exports are
smoothed (several samples a pixel), so flight movies no longer shimmer.
s012: flights export as 16:9 H.264 (720p, 1080p or 4K) at a chosen quality.
s013: Landscape -- fractal terrain (rolling hills, ridged mountains, alien
mesas) seen from a camera you walk and fly, with sun, shadows, haze, water
and snow; open a photo and its skyline shapes the mountains and its light
colours the world. s014: people -- Shift+click the land to stand a traveller,
a walker or the photo's own person (rebuilt from its fractal rules) there,
lit and shadowed by the land's sun. s015: weather -- rain wears the
mountains into gullies, gathers into rivers and lakes that mirror the hills,
falls in steps over cliffs as waterfalls, and cumulus drift among the peaks,
shading the land. s016: fly over it -- banking through the valleys, climbing
over the ridges, the clouds drifting by -- and export the flight as a film.

## Build

Fedora: `sudo dnf install gtkmm4.0-devel spdlog-devel libepoxy-devel cmake gcc-c++ ninja-build`

```bash
./build.sh                  # build/benoit and build/benoit_selftest
./build/benoit_selftest     # the GTK-free core, headless
./build/benoit
```

## Install

```bash
./install.sh                # ~/.local, no sudo
./install.sh --system       # /usr/local (sudo)
./install.sh --prefix DIR   # anywhere; --build builds first
./uninstall.sh              # same options; removes exactly what was installed
./uninstall.sh --purge      # also settings / recents / cache, never your work
```

## License

MIT -- see LICENSE.
