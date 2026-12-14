cmake_minimum_required(VERSION 3.20)
project(benoit VERSION 0.1.0 LANGUAGES C CXX)

# Faster rebuilds when the tools are there; nothing changes when they aren't.
find_program(CCACHE_PROGRAM ccache)
if(CCACHE_PROGRAM)
    set(CMAKE_C_COMPILER_LAUNCHER   "${CCACHE_PROGRAM}")
    set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_PROGRAM}")
endif()
find_program(MOLD_PROGRAM mold)
if(MOLD_PROGRAM)
    add_link_options(-fuse-ld=mold)
endif()

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Debug CACHE STRING "Build type" FORCE)
endif()

find_package(PkgConfig REQUIRED)
pkg_check_modules(GTKMM REQUIRED gtkmm-4.0)
pkg_check_modules(EPOXY REQUIRED epoxy)   # s003: GL entry points (GTK itself uses it)
find_package(spdlog REQUIRED)

# ── benoit_core -- the GTK-free core (the model side of the one real seam) ──────
# No gtkmm on this library's link line, BY DESIGN: a stray UI include under
# core/ fails to compile, so the seam is enforced by the build graph and the
# core stays headless-testable. (docs/two-layer-seam.md.)
add_library(benoit_core STATIC
    src/core/Recents.cpp
    src/core/TextMap.cpp
    # The SHORTCUT-REGISTRY paradigm: one list, two consumers (App wires accels
    # from it, ShortcutsDialog renders from it) so a key and its advertised row
    # can't drift. GTK-free, so it lives in core and the selftest guards it
    # headless -- a pure test proves no two chords collide.
    src/core/Shortcuts.cpp
    # The UNDO paradigm (s046): core/Undo.hpp is the journal (header-only, a
    # template over the app's store); Stones is the demo model + its verbs +
    # the verb table the selftest gate walks. docs/undo.md.
    src/core/Stones.cpp
    # s002 -- the fractal model: families (pure functions of a point), the
    # view + document + its undoable verbs, palettes, and the threaded CPU
    # renderer the window draws with (and the GPU path will be checked against).
    src/core/Fractal.cpp
    src/core/Palette.cpp
    src/core/View.cpp
    src/core/Render.cpp
    # s005: the photo orbit trap.
    src/core/Trap.cpp
    # s005: saved work, the .benoit folder bundle (view.json + the photo).
    src/core/Bundle.cpp
    # s006: iterated function systems -- the maps and the chaos game.
    src/core/Ifs.cpp
    src/core/Collage.cpp
    # s007: fractal decode -- a partitioned IFS of the photo.
    src/core/Pifs.cpp
    src/core/Blend.cpp
    src/core/Export.cpp
    src/core/Flight.cpp
    # s013: fractal landscapes -- terrain, the photo as reference, the renderer.
    src/core/Land.cpp
    # s017: space -- nebulas, galaxies, starfields.
    src/core/Space.cpp
)
# The escape-time loop is the app's hot path: optimise those two files even in
# the default Debug build, so exploring stays quick without a Release build.
set_source_files_properties(src/core/Fractal.cpp src/core/Render.cpp src/core/Trap.cpp src/core/Ifs.cpp src/core/Pifs.cpp src/core/Blend.cpp src/core/Land.cpp src/core/Space.cpp
    PROPERTIES COMPILE_OPTIONS "-O2")
# std::jthread in the renderer.
find_package(Threads REQUIRED)
target_link_libraries(benoit_core PUBLIC Threads::Threads)
target_include_directories(benoit_core PUBLIC include)
# Vendored nlohmann/json (header-only, MIT), PRIVATE -- an implementation detail
# of the pump, no consumer inherits the include (CANON: surprise-free build).
target_include_directories(benoit_core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/third_party)

# ── Headless selftest -- exercises the core with no display ────────────────────
add_executable(benoit_selftest src/selftest.cpp)
target_link_libraries(benoit_selftest PRIVATE benoit_core)

# ── App resources (gresource) -- the RESOURCE-PIPELINE paradigm ────────────────
# glib-compile-resources embeds resources/benoit.gresource.xml into a C source;
# App::on_activate registers it and points the icon theme at the bundle so
# set_icon_name("benoit-logo-symbolic") resolves out of the binary. The generated
# .c compiles as C (project enables C above) so benoit_resources_get_resource()
# has C linkage, matching the extern "C" prototype in App.cpp. Adding an icon:
# drop the .svg in resources/icons/scalable/apps/, list it in the .xml, rebuild.
# (docs/resources-and-dialog-lifetime.md)
find_program(GLIB_COMPILE_RESOURCES glib-compile-resources REQUIRED)
set(BENOIT_GRESOURCE_XML "${CMAKE_CURRENT_SOURCE_DIR}/resources/benoit.gresource.xml")
set(BENOIT_RESOURCES_C   "${CMAKE_CURRENT_BINARY_DIR}/benoit-resources.c")
file(GLOB BENOIT_RESOURCE_FILES
     "${CMAKE_CURRENT_SOURCE_DIR}/resources/icons/scalable/apps/*.svg"
     "${CMAKE_CURRENT_SOURCE_DIR}/data/io.github.scott8420.Benoit.svg"
     "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
add_custom_command(
    OUTPUT  "${BENOIT_RESOURCES_C}"
    COMMAND "${GLIB_COMPILE_RESOURCES}"
            --target "${BENOIT_RESOURCES_C}"
            --generate-source
            --c-name benoit_resources
            benoit.gresource.xml
    WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}/resources"
    DEPENDS "${BENOIT_GRESOURCE_XML}" ${BENOIT_RESOURCE_FILES}
    COMMENT "Compiling gresource bundle (benoit-resources.c)"
    VERBATIM)

# ── benoit -- the GTK app ───────────────────────────────────────────────────────
# The Shell is a SPLIT CLASS across TUs by category (see the index in
# include/Shell.hpp); all parts compile into the one benoit::Shell.
add_executable(benoit
    ${BENOIT_RESOURCES_C}
    src/main.cpp
    src/App.cpp
    # Follows the desktop's light/dark preference (GTK4 will not do it for us
    # and we do not link libadwaita). Needs no new dependency: the D-Bus and
    # GSettings calls are GIO, which gtkmm-4.0 already brings in.
    src/Appearance.cpp
    # s002: the explorer canvas -- draws the view, turns input into verbs.
    src/ExplorerView.cpp
    # s003: the live view on the GPU (GtkGLArea + fragment shader; GL via epoxy).
    src/GpuView.cpp
    # s004: the Julia set under the cursor, live in a corner.
    src/JuliaPreview.cpp
    # s004: the palette editor (a popover; every control is a verb).
    src/PaletteEditor.cpp
    # s005: the trap's photos (loaded once, shared) and the Photo popover.
    src/Photos.cpp
    src/PhotoPanel.cpp
    # s006: the IFS family's popover, and the maths pages (the left drawer).
    src/IfsPanel.cpp
    src/DecodePanel.cpp
    src/LandPanel.cpp
    src/SpacePanel.cpp
    src/BlendPanel.cpp
    src/ExportDialog.cpp
    src/FlightPanel.cpp
    src/Explain.cpp
    src/Shell.cpp
    src/Shell_zones.cpp
    src/Shell_bindings.cpp
    src/Shell_handlers.cpp
    src/Shell_helpers.cpp
    src/AboutWindow.cpp
    src/ShortcutsDialog.cpp
    src/Registry.cpp
    src/Log.cpp
)
target_include_directories(benoit PRIVATE include ${GTKMM_INCLUDE_DIRS} ${EPOXY_INCLUDE_DIRS})
target_link_libraries(benoit     PRIVATE ${GTKMM_LIBRARIES} ${EPOXY_LIBRARIES} benoit_core spdlog::spdlog)
target_compile_definitions(benoit PRIVATE BENOIT_VERSION="${PROJECT_VERSION}")
target_link_directories(benoit   PRIVATE ${GTKMM_LIBRARY_DIRS})
target_compile_options(benoit    PRIVATE ${GTKMM_CFLAGS_OTHER})
