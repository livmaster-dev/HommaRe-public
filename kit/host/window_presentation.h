// window_presentation.h - the pointer-confinement arithmetic the window host
// uses, kept free of any window API so the tests can run it.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

struct HostRect {
    double x = 0, y = 0, w = 0, h = 0;
    bool empty() const {
        return w <= 0 || h <= 0;
    }
};

// Keep the associated, accelerated pointer away from desktop hot edges. Map
// this slightly inset travel area back onto every game pixel, including the
// outermost row/column used by edge scrolling. Reach the last pixel one point
// before the far clip boundary, independent of fractional boundary rounding.
inline HostRect host_pointer_confinement_rect(HostRect bounds) {
    if (bounds.w <= 10 || bounds.h <= 10)
        return {};
    return {bounds.x + 4, bounds.y + 4, bounds.w - 8, bounds.h - 8};
}
inline int host_confined_pointer_pixel(double point, double origin, double extent, int pixels,
                                       bool flip = false) {
    if (extent <= 1 || pixels <= 1)
        return 0;
    double t = std::clamp((point - origin) / (extent - 1), 0.0, 1.0);
    if (flip)
        t = 1.0 - t;
    return int(std::lround(t * (pixels - 1)));
}

// A screen held upright, with room for controls under a landscape picture (a
// phone). One only a little taller than wide - the inner screen of a foldable,
// 2076x2152 - is not: the game fills it as it is.
inline bool host_upright_screen(int w, int h) {
    return w > 0 && int64_t(h) * 5 > int64_t(w) * 6;
}

// The screen size a game is told about. A phone held upright reports a
// portrait screen, but games choose a landscape mode from it and the portrait
// game rectangle needs a landscape image, so there the longer side is the width.
inline void host_landscape_screen_size(int w, int h, int *out_w, int *out_h) {
    const bool upright = host_upright_screen(w, h);
    *out_w = upright ? h : w;
    *out_h = upright ? w : h;
}
