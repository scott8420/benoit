#pragma once
// ExportDialog -- s009: the final render, as a file. Pick a size (the
// window's, 2x, 4x, 8x, or any), a format (PNG, TIFF, JPEG -- whichever this
// system's GdkPixbuf can write), then a file; the picture renders off the UI
// thread (core::export_tiles) straight into the file's pixels, with a
// progress bar and Cancel, and is written in the same thread.
//
// Not a step: exporting changes nothing in the document. One instance, owned
// by the Shell like the About window; closing it cancels a running export.
#include "core/Blend.hpp"
#include "core/Export.hpp"
#include "core/Image.hpp"
#include "core/View.hpp"
#include "widgets/Widgets.hpp"

#include <gdkmm/pixbuf.h>
#include <glibmm/dispatcher.h>
#include <gtkmm/checkbutton.h>
#include <gtkmm/progressbar.h>
#include <gtkmm/window.h>

#include <atomic>
#include <functional>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <thread>
#include <vector>

namespace benoit {

struct ExportRequest {
    core::View view;
    std::shared_ptr<const core::Image> photo;   // the view's photo, if loaded
    core::BlendMask mask;                      // the blend's mask, when the blend is on
    int win_w = 1280, win_h = 800;             // the canvas, in device pixels
    std::string name = "Benoit";               // the file's suggested name (no extension)
    std::string folder;                        // where to suggest it ("" = the dialog's choice)
    bool flight = false;                       // s010: the view's track, as a video or frames
};

class ExportDialog : public Gtk::Window {
public:
    explicit ExportDialog(Gtk::Window& parent);
    ~ExportDialog() override;
    void open(ExportRequest r);
    // "Exported Sea.png (3840 x 2400, 4.1 s)" -- or why it was not.
    void set_on_done(std::function<void(const std::string&)> f) { m_on_done = std::move(f); }

private:
    void set_size_preset(int k);
    struct PresetRef { const char* name; int w, h, times; };
    std::span<const PresetRef> presets() const;   // s012: pictures (x the window) or flights (16:9)
    void on_width();
    void on_height();
    void update_info();
    int  supersample() const;
    core::VideoQuality quality() const;   // s012             // s011: 1..4 from the Smoothing list
    void choose_file();
    void start(const std::string& path);
    void stop();
    void on_progress();
    void running(bool on);
    void start_flight(const std::string& path);
    void find_encoder();
    std::string format_key() const;            // png / tiff / jpeg / video / frames

    Gtk::Window&      m_parent;
    ExportRequest     m_req;
    widgets::Box      m_page;
    widgets::DropDown m_preset;
    widgets::SpinButton m_w, m_h;
    Gtk::CheckButton  m_keep;
    widgets::DropDown m_format;
    widgets::DropDown m_fps;
    widgets::DropDown m_smooth;           // s011: samples per pixel
    widgets::DropDown m_quality;          // s012: video size / quality
    Gtk::Box*         m_quality_row = nullptr;
    Gtk::Box*         m_fps_row = nullptr;
    widgets::Label    m_info;
    Gtk::ProgressBar  m_bar;
    widgets::Button   m_cancel, m_go;
    std::vector<std::string> m_formats;   // GdkPixbuf names: png, tiff, jpeg
    std::vector<std::string> m_shown_formats;   // what the Format list holds now
    std::string       m_ffmpeg;           // s010: its path, "" if none
    std::string       m_encoder;          // libx264, libopenh264, libvpx-vp9 or mpeg4 ("" = none found)
    bool              m_encoder_checked = false;
    bool              m_syncing = false;
    double            m_aspect = 16.0 / 9.0;   // s012: the shape "Keep the shape" holds

    // The run.
    std::jthread              m_thread;
    std::atomic<bool>         m_stop{false};
    std::atomic<double>       m_progress{0};
    std::atomic<bool>         m_writing{false};
    std::atomic<int>          m_frames_total{0};
    Glib::Dispatcher          m_tick, m_finished;
    std::mutex                m_mx;
    std::string               m_result;   // set by the worker, read on m_finished
    bool                      m_running = false;
    std::function<void(const std::string&)> m_on_done;
};

}  // namespace benoit
