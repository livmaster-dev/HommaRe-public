// view.h - the native launcher's screens on Linux, drawn on the canvas: the
// game's own look while its textures are on this computer
// (apple/LauncherSkinView.swift), the flat look otherwise
// (apple/LauncherView.swift), the progress, settings and alert dialogs over
// them. Laid out and drawn afresh for each frame; what can be clicked is
// what the last frame drew.
#pragma once
#include "../launcher_canvas.h"
#include "layout.h"
#include "model.h"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace launcher::native {

class View {
  public:
    explicit View(Model &model) : model_(model) {}
    // Lays out and draws the launcher over all of `canvas`, `density` pixels
    // a point.
    void draw(Canvas &canvas, float density);
    // The pointer at (x, y) in the canvas's pixels: moved, pressed, let go,
    // gone from the window. True when the screen changes.
    bool pointer(float x, float y);
    bool press(float x, float y);
    bool release(float x, float y);
    bool leave();
    // The wheel, in lines down.
    bool wheel(float lines);
    // A key (SDL_Keycode) with its modifiers (SDL_Keymod).
    bool key(uint32_t key, uint16_t mods);
    // Something is dragged over the window.
    bool dragging(bool on);
    bool settings_shown() const {
        return settings_;
    }

    // The frame being drawn (view.cpp), and what it keeps between frames.
    struct Ui;
    bool settings_ = false, menu_ = false;
    Rect menu_anchor_;
    // The flat column's scroll, in points.
    float scroll_ = 0, scroll_max_ = 0;
    // A dialog taller than the window (settings, GOG) scrolls instead of
    // shrinking to a strip: how far, in the window's points, and which one.
    float modal_scroll_ = 0, modal_scroll_max_ = 0;
    std::string modal_shown_;
    // A square window's settings: the section shown (Look::square). Its
    // progress: the first step of the install under way, a Progress::Phase
    // (-1 none yet).
    int square_section_ = 0, progress_first_ = -1;
    // What the system keeps clear of the window (its camera's cutout), in
    // points: the bridge sets it from the window's safe area.
    Insets safe_;
    // The square settings' box, and the state it was measured for.
    Box square_box_;
    std::string square_box_key_;
    // Under a dialog the screen does not change while the dialog scrolls:
    // drawn once with the dialog's dim, kept, and copied while its key holds.
    // The key takes `epoch_`, which anything that may change the screen
    // moves on (an action, a key, the model's news: changed()).
    std::vector<uint8_t> underlay_;
    std::string underlay_key_;
    uint64_t epoch_ = 0;
    void changed() {
        ++epoch_;
    }
    // The buttons Return and Escape press on the screen drawn last.
    std::function<void()> default_action_, cancel_action_;
    // A button let go of stays drawn pressed a moment: a tap's press and
    // release come in one batch of events, before any frame shows the press.
    // Its key, and until when (SDL_GetTicks).
    std::string flash_;
    uint64_t flash_until_ = 0;
    // True once when the flash has run out (at `now`, SDL_GetTicks): a frame
    // without it is due.
    bool flash_over(uint64_t now);
    // Play was pressed: the game's name while the frame says it is starting
    // (the bridge shows that frame before it hands over; the game takes a
    // moment to come up).
    std::string starting_;

    // GPU layers, when the presenter composes them (layering_, set by it): a
    // square window's settings rows are drawn once into a picture of their
    // own and shown through `window`, `offset` rows down, over the rest of the
    // frame (the canvas), which is drawn again only when it changes. A
    // finger's scroll then costs the CPU nothing but the hit regions.
    struct Layer {
        std::vector<uint8_t> px; // premultiplied, in the canvas's order
        int w = 0, h = 0;
        uint64_t gen = 0;        // moves on with each new picture
        std::string key;
    };
    struct Layers {
        bool on = false;           // this frame is the canvas and the layers
        bool base_changed = false; // the canvas was drawn afresh
        Layer rows;
        Rect window;
        int offset = 0;
        Layer rule; // the shade over the rows' foot while more lie below
        Rect rule_at;
        bool rule_shown = false;
    };
    bool layering_ = false;
    Layers layers_;
    // What a draw makes: everything, the frame without the rows, or the rows.
    enum class Part { All, Base, Rows };
    Part part_ = Part::All;
    // From the frame without the rows, for the rows' own pass: their column
    // in the canvas's pixels and the space that puts its top at 0; from the
    // measuring pass, where the rows end and where they begin (points, no
    // scroll).
    float rows_ox_ = 0, rows_oy_ = 0, rows_s_ = 1, rows_top_ = 0, rows_end_ = 0;
    // A picture with transparency, from `paint` drawn once over black and
    // once over white; true when it was made afresh (its key changed).
    bool make_layer(Layer &l, const std::string &key, int w, int h, bool bgra,
                    const std::function<void(Canvas &)> &paint);
    // Pictures made from others for one size: shadows, backdrops, cards.
    std::map<std::string, Image> cache_;
    // Of each shadow in cache_, per row of its shape (before the blur) the
    // run the shape covers fully, which the shape drawn next hides.
    std::map<std::string, std::vector<std::pair<int, int>>> covered_;
    std::map<const Image *, Image> white_;

  private:
    friend struct Ui;
    struct Region {
        Rect r;
        std::string key;
        std::function<void()> action;
        bool enabled = true;
    };
    // The topmost region under (x, y), or nullptr.
    const Region *at(float x, float y) const;
    bool update_hover();
    // The frame as layers (Layers), when it can be: true when drawn so.
    bool draw_layered(Canvas &canvas, float density);
    std::string base_key_, rows_key_;
    std::vector<Region> base_regions_, rows_regions_;
    std::function<void()> base_default_, base_cancel_;
    float rows_max_ = 0;

    Model &model_;
    std::vector<Region> regions_;
    std::string hover_, pressed_;
    float mx_ = -1, my_ = -1;
    bool drag_ = false;
};

} // namespace launcher::native
