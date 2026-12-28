// layout.h - the native launcher's layout decisions on Linux, apart from the
// drawing so the tests can check them: which look a window gets and at what
// scale (LauncherRootView in apple/LauncherView.swift), how a modal shrinks to
// fit (SkinModal), views laid side by side that wrap (SkinFlow), and the
// layouts of a window about as wide as tall (a foldable's inner screen) and of
// a phone's held sideways.
#pragma once
#include <vector>

namespace launcher::native {

struct Look {
    // A window about as wide as tall and roomy (square_window): laid out in
    // its own points, the games as cards over the selected one's panel, the
    // dialogs nearly as big as the window, in either look.
    bool square = false;
    // A phone held sideways (phone_window): in its own points too, the games
    // as a list beside the selected one's panel, the dialogs as tall as the
    // window; made of the same parts as the square one.
    bool phone = false;
    // Either of them: the dialogs on the sheet, nothing scaled down.
    bool panels() const {
        return square || phone;
    }
    // The game's own look (its textures are on this computer and there is
    // room), else the flat one; the flat look's list beside a large card
    // where the window is wide, a column otherwise.
    bool skinned = false, wide = false;
    // The skinned screens are laid out at no less than 1200 x 760 points and
    // scaled down to fit, as the game draws its own: `scale` (at most 1) and
    // the size they are laid out at.
    float scale = 1, width = 0, height = 0;
};
Look choose_look(float width, float height, bool have_skin);

// The window's shape alone decides it, never the device: 0.85 <= w/h <= 1.2
// and the shorter side at least 480 points.
bool square_window(float width, float height);
// A window sideways and too short for the layouts of a desktop or a tablet,
// which came out at half their size there: 300 to 560 points tall, 560 wide or
// more. By its shape alone, as the square one.
bool phone_window(float width, float height);

// The square layout's measures, in points (the design's dp).
namespace square {
// The window's margins and the space between panels; `kAir` more at least
// over and under what is shown, which is centred in the rest.
constexpr float kSide = 16, kTop = 12, kBottom = 14, kGap = 12, kAir = 16;
// What is shown is no wider than this, centred.
constexpr float kMaxWidth = 680;
// Anything pressed, and the main buttons.
constexpr float kTouch = 48, kMain = 56;
// A segmented choice's height, a settings section's button.
constexpr float kSegment = 44, kSection = 52;
} // namespace square

struct Box {
    float x = 0, y = 0, w = 0, h = 0;
};
// What the system keeps clear at each edge (a camera's cutout), in points.
struct Insets {
    float l = 0, t = 0, r = 0, b = 0;
};
// The window less its margins and the system's insets.
Box square_content(float width, float height, Insets safe = {});
// A dialog over the window: as wide as that less 32 points (640 at most),
// as tall as `natural` but no less than 60 % of the window, and `kAir` clear
// of the margins over and under it at least; centred.
Box square_dialog(float width, float height, float natural, Insets safe = {});
// The phone layout's measures, in points.
namespace phone {
constexpr float kSide = 16, kTop = 12, kBottom = 12, kGap = 12;
// What is shown is no wider than this, a dialog than that; centred.
constexpr float kMaxWidth = 1000, kDialog = 780;
// The games' column: this part of the width, between these.
constexpr float kList = 0.37f, kListMin = 240, kListMax = 350;
// A game's row at most.
constexpr float kRow = 104;
} // namespace phone
// The window less the phone layout's margins and the system's insets, centred
// where it is wider than kMaxWidth.
Box phone_content(float width, float height, Insets safe = {});
// A dialog over it: `natural` tall, no taller than that; centred.
Box phone_dialog(float width, float height, float natural, Insets safe = {});
// The games' column's width in a content `width` wide.
float phone_list_width(float width);

// The games' cards side by side across `width`: each one's width.
float square_card_width(float width, int count);

// A dialog of `natural` size over a window: scaled down to leave 16 points
// round it, never up.
float modal_scale(float width, float height, float natural_width, float natural_height);

// Items of `widths` side by side, `spacing` apart, onto the next row where
// `width` runs out: each item's row (0 first) and x.
struct FlowPlace {
    int row;
    float x;
};
std::vector<FlowPlace> flow(const std::vector<float> &widths, float width, float spacing);

} // namespace launcher::native
