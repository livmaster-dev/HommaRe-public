// layout.cpp - see layout.h.
#include "layout.h"

#include <algorithm>

namespace launcher::native {

bool square_window(float width, float height) {
    if (width <= 0 || height <= 0)
        return false;
    const float aspect = width / height;
    return aspect >= 0.85f && aspect <= 1.2f && std::min(width, height) >= 480;
}

bool phone_window(float width, float height) {
    return width >= 560 && height >= 300 && height < 560 && width / height > 1.2f;
}

Look choose_look(float width, float height, bool have_skin) {
    Look l;
    l.square = square_window(width, height);
    l.phone = phone_window(width, height);
    if (l.panels()) {
        // Either look, at the window's own points: nothing scaled down.
        l.skinned = have_skin;
        l.width = width;
        l.height = height;
        return l;
    }
    l.wide = width >= 760 && height >= 480 && (width > height || width >= 1000);
    // A desktop window sideways, as the game itself plays, gets the game's
    // look and scales to fit; upright or very small, the flat one.
    const bool landscape = width > height && width >= 640 && height >= 320;
    l.skinned = have_skin && (l.wide || landscape);
    l.scale = l.skinned ? std::min({1.0f, width / 1200, height / 760}) : 1;
    l.width = width / l.scale;
    l.height = height / l.scale;
    return l;
}

float modal_scale(float width, float height, float natural_width, float natural_height) {
    return std::max(0.05f,
                    std::min({1.0f, (width - 32) / natural_width, (height - 32) / natural_height}));
}

Box square_content(float width, float height, Insets safe) {
    using namespace square;
    return {kSide + safe.l, kTop + safe.t, std::max(0.0f, width - 2 * kSide - safe.l - safe.r),
            std::max(0.0f, height - kTop - kBottom - safe.t - safe.b)};
}

Box square_dialog(float width, float height, float natural, Insets safe) {
    using namespace square;
    const Box c = square_content(width, height, safe);
    Box b;
    b.w = std::min(640.0f, c.w);
    b.h = std::max(std::min(c.h, 0.6f * height), std::min(natural, c.h - 2 * kAir));
    b.x = c.x + (c.w - b.w) / 2;
    b.y = c.y + (c.h - b.h) / 2;
    return b;
}

Box phone_content(float width, float height, Insets safe) {
    using namespace phone;
    Box b{kSide + safe.l, kTop + safe.t, std::max(0.0f, width - 2 * kSide - safe.l - safe.r),
          std::max(0.0f, height - kTop - kBottom - safe.t - safe.b)};
    if (b.w > kMaxWidth) {
        b.x += (b.w - kMaxWidth) / 2;
        b.w = kMaxWidth;
    }
    return b;
}

Box phone_dialog(float width, float height, float natural, Insets safe) {
    const Box c = phone_content(width, height, safe);
    Box b;
    b.w = std::min(phone::kDialog, c.w);
    b.h = std::min(natural, c.h);
    b.x = c.x + (c.w - b.w) / 2;
    b.y = c.y + (c.h - b.h) / 2;
    return b;
}

float phone_list_width(float width) {
    return std::clamp(width * phone::kList, phone::kListMin, phone::kListMax);
}

float square_card_width(float width, int count) {
    return count > 0 ? (width - float(count - 1) * square::kGap) / float(count) : width;
}

std::vector<FlowPlace> flow(const std::vector<float> &widths, float width, float spacing) {
    std::vector<FlowPlace> out;
    int row = 0;
    float x = 0;
    bool empty = true;
    for (float w : widths) {
        if (!empty && x + spacing + w > width) {
            ++row;
            x = 0;
            empty = true;
        }
        if (!empty)
            x += spacing;
        out.push_back({row, x});
        x += w;
        empty = false;
    }
    return out;
}

} // namespace launcher::native
