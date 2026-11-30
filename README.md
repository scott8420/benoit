# Benoit

A fractal workshop for GNOME: explore Mandelbrot and Julia sets live, then
bring in a photo -- a tree, a landscape, a portrait -- and fractalize it with
orbit traps, IFS collage (Barnsley's collage theorem and the chaos game) or a
fractal-decode rebuild, masking where the fractal takes over.

Named for Benoit Mandelbrot. gtkmm 4 / C++23, started from the Cairn seed.

**Status:** s003 -- the explorer: Mandelbrot, Julia and Burning Ship, drawn
live on the GPU and on the CPU past single precision. Drag to pan, scroll to
zoom, Shift+drag a box to zoom in, Ctrl+drag to zoom out, right-click the
Mandelbrot for its Julia set; iterations rise as you zoom; every move undoable.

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
