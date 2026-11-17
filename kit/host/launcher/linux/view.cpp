// view.cpp - see view.h.
#include "view.h"

#include "layout.h"
#include "l10n.h"
#include "text.h"
#include "version.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>

namespace launcher::native {

namespace {

Color rgb(uint32_t v, float a = 1) {
    return {uint8_t(v >> 16), uint8_t(v >> 8), uint8_t(v), uint8_t(std::lround(a * 255))};
}

Color rgbf(float r, float g, float b, float a = 1) {
    return {uint8_t(std::lround(r * 255)), uint8_t(std::lround(g * 255)),
            uint8_t(std::lround(b * 255)), uint8_t(std::lround(a * 255))};
}

Color alpha(Color c, float a) {
    c.a = uint8_t(std::lround(float(c.a) * a));
    return c;
}

// The game's look (SkinColor).
namespace skin_color {
const Color navy = rgb(0x1d2a55), navy_hover = rgb(0x3b57a8), gold = rgb(0xf6c94c),
            gold_hover = rgb(0xffe08a), gold_disabled = rgb(0x9c8045), gold_shadow = rgb(0x2a1a05),
            brown = rgb(0x6b3d12), ink = rgb(0x3a2a17), ink_soft = rgb(0x4a3a22),
            ink_muted = rgb(0x5a4529), soon = rgb(0x6f5d40), cream = rgb(0xf1e3c4),
            legal = rgb(0xd9c7a3), night = rgb(0x1a0f07), dialog_text = rgb(0xf6ead0),
            dialog_soft = rgb(0xeadcbc);
}

// The flat look (Theme).
namespace theme {
const Color ink = rgbf(0.035f, 0.04f, 0.055f), gold = rgbf(0.89f, 0.73f, 0.43f),
            gold_deep = rgbf(0.70f, 0.50f, 0.22f), text = rgbf(0.96f, 0.96f, 0.96f),
            dim = rgbf(0.70f, 0.70f, 0.70f), faint = rgbf(0.46f, 0.46f, 0.46f);
const Color stroke = rgbf(1, 1, 1, 0.12f);

Color accent(const std::string &hex) {
    if (hex.size() != 7 || hex[0] != '#')
        return gold;
    char *end = nullptr;
    const unsigned long v = strtoul(hex.c_str() + 1, &end, 16);
    return end && !*end ? rgb(uint32_t(v)) : gold;
}
} // namespace theme

// Layout units (points, or the skinned layout's own) onto the canvas's pixels.
struct Space {
    float ox = 0, oy = 0, s = 1;
    float x(float v) const {
        return ox + v * s;
    }
    float y(float v) const {
        return oy + v * s;
    }
    Rect r(float x0, float y0, float w, float h) const {
        const int l = int(std::lround(x(x0))), t = int(std::lround(y(y0)));
        return {l, t, int(std::lround(x(x0 + w))) - l, int(std::lround(y(y0 + h))) - t};
    }
};

struct Style {
    Style(Face face = Face::Sans, float size = 13, Color color = {255, 255, 255, 255},
          float tracking = 0, bool upper = false, float spacing = 0,
          std::optional<Color> shadow = {})
        : face(face), size(size), color(color), tracking(tracking), upper(upper), spacing(spacing),
          shadow(shadow) {}
    Face face;
    float size;
    Color color;
    float tracking;
    bool upper;
    float spacing; // between lines
    std::optional<Color> shadow;
};

std::string version_text() {
    std::string v = POP_RECOMP_VERSION;
    if (!v.empty() && v[0] == 'v')
        v.erase(0, 1);
    return v == "unknown" ? "" : v;
}

std::string joined(const std::vector<std::string> &parts, const char *sep) {
    std::string out;
    for (const std::string &p : parts)
        if (!p.empty())
            out += (out.empty() ? "" : sep) + p;
    return out;
}

// What the selected game's state means to the player (StatusInfo).
struct StatusInfo {
    std::string label, detail;
    Color color;
};

StatusInfo status_info(const Entry &e) {
    // The game's files are here but this app cannot play it yet.
    if (!e.playable_here && !e.interrupted() && e.state.kind != GameState::NotFound)
        return {t("portInTheWorks"), t("comingSoonDetail"), rgbf(0.62f, 0.66f, 0.95f)};
    const Color orange = rgbf(0.98f, 0.66f, 0.30f);
    switch (e.state.kind) {
    case GameState::Ready:
        return {t("ready"), e.root.empty() ? "" : location(e.root), rgbf(0.45f, 0.85f, 0.55f)};
    case GameState::WrongVersion:
        return {t("wrongVersion"), wrong_version_detail(e.state.digest), orange};
    case GameState::Incomplete:
        return {t("incomplete"), incomplete_detail(e.state.missing), orange};
    case GameState::Interrupted:
        return {t("interrupted"), interrupted_detail(e.state.setup), theme::gold};
    default:
#ifdef __ANDROID__
        // The installers come to the device with the Files app, as on an iPad.
        return {t("notFound"), t("notFoundDetail.iosInstaller"), theme::dim};
#else
        return {t("notFound"), t("notFoundDetail.mac"), theme::dim};
#endif
    }
}

// The same on the parchment (SkinStatus).
// The main button of a game that is not here: GOG.com's panel where the
// launcher can download (gog.h), else the installers' picker.
void install_start(Model &m) {
    if (m.gog_available())
        m.show_gog();
    else
        m.pick_installer();
}

std::pair<std::string, Color> skin_status(const Entry &e) {
    if (!e.playable_here && !e.interrupted() && e.state.kind != GameState::NotFound)
        return {t("portInTheWorks"), rgb(0x7a4a12)};
    const std::string label = e.can_play() ? t("readyToPlay") : status_info(e).label;
    switch (e.state.kind) {
    case GameState::Ready:
        return {label, rgb(0x2f5a1c)};
    case GameState::NotFound:
        return {label, skin_color::ink_muted};
    case GameState::Interrupted:
        return {label, skin_color::brown};
    default:
        return {label, rgb(0x8a2e10)};
    }
}

} // namespace

// One frame being drawn.
struct View::Ui {
    View &v;
    Canvas &c;
    Model &m;
    float density;
    Space sp;
    Look look;
    const Skin *skin = nullptr;

    Font font(const Style &st) const {
        return {st.face, st.size * sp.s, st.tracking * sp.s};
    }
    std::string shown(const std::string &s, const Style &st) const {
        return st.upper ? upper(s) : s;
    }
    float width(const std::string &s, const Style &st) const {
        return text_width(shown(s, st), font(st)) / sp.s;
    }
    float line(const Style &st) const {
        return line_height(font(st)) / sp.s;
    }
    // One line with its top at y; `align` 0 leading, 0.5 centred, 1 trailing
    // within `w` (0: from x).
    void say(float x, float y, const std::string &s, const Style &st, float w = 0,
             float align = 0) {
        const Font f = font(st);
        const std::string text = shown(s, st);
        const float tw = text_width(text, f);
        const float px = sp.x(x) + (w > 0 ? (w * sp.s - tw) * align : 0);
        const float base = sp.y(y) + ascent(f);
        if (st.shadow)
            draw_text(c, px, base + std::max(1.0f, sp.s), text, f, *st.shadow);
        draw_text(c, px, base, text, f, st.color);
    }
    std::vector<std::string> wrap(const std::string &s, const Style &st, float w) const {
        return wrap_text(shown(s, st), w * sp.s, font(st));
    }
    float height(size_t lines, const Style &st) const {
        return lines ? float(lines) * line(st) + float(lines - 1) * st.spacing : 0;
    }
    void lines(float x, float y, float w, const std::vector<std::string> &ls, const Style &st,
               float align = 0) {
        Style plain = st;
        plain.upper = false; // wrapped already shown
        for (size_t i = 0; i < ls.size(); ++i)
            say(x, y + float(i) * (line(st) + st.spacing), ls[i], plain, w, align);
    }
    // The text cut to `w` with an ellipsis.
    std::string fit(const std::string &s, const Style &st, float w, Cut cut = Cut::Tail) const {
        return fit_text(shown(s, st), w * sp.s, font(st), cut);
    }
    // A one-line text shrunk (down to `least` of its size) to fit `w`.
    Style shrink(const std::string &s, Style st, float w, float least) const {
        const float full = width(s, st);
        // A little under the exact share: pixel rounding must not wrap it.
        if (full > w && full > 0)
            st.size *= std::max(least, w / full * 0.98f);
        return st;
    }

    bool hovered(const std::string &key) const {
        return v.hover_ == key;
    }
    bool pressed(const std::string &key) const {
        return v.pressed_ == key && v.hover_ == key;
    }
    // Where what is drawn can be pressed: a scrolled list's rows hidden under
    // its header and footer cannot (w 0: anywhere).
    Rect hit_clip{0, 0, 0, 0};
    void hit(Rect r, const std::string &key, std::function<void()> action, bool enabled = true) {
        if (hit_clip.w > 0) {
            const int l = std::max(r.x, hit_clip.x), t = std::max(r.y, hit_clip.y);
            const int rr = std::min(r.x + r.w, hit_clip.x + hit_clip.w),
                      b = std::min(r.y + r.h, hit_clip.y + hit_clip.h);
            if (rr <= l || b <= t)
                return;
            r = {l, t, rr - l, b - t};
        }
        v.regions_.push_back({r, key, std::move(action), enabled});
    }
    void hit(float x, float y, float w, float h, const std::string &key,
             std::function<void()> action, bool enabled = true) {
        hit(sp.r(x, y, w, h), key, std::move(action), enabled);
    }

    void picture(const Image &img, float x, float y, float w, float h, int opacity = 255,
                 Blend b = Blend::Over) {
        c.image(img, sp.r(x, y, w, h), opacity, b);
    }
    void nine(const Image &img, float x, float y, float w, float h, int top, int left, int bottom,
              int right, int opacity = 255, Blend b = Blend::Over, bool middle = true) {
        c.nine_slice(img, sp.r(x, y, w, h), top, left, bottom, right, sp.s, opacity, b, middle);
    }
    // `img` filling the box, cut to its shape; `align` 0 keeps its top, 0.5 its middle.
    void cover(const Image &img, Rect dst, float align = 0, int opacity = 255) {
        if (img.empty() || dst.w <= 0 || dst.h <= 0)
            return;
        const float da = float(dst.w) / float(dst.h), ia = float(img.w) / float(img.h);
        Rect src{0, 0, img.w, img.h};
        if (ia > da) {
            src.w = std::max(1, int(float(img.h) * da));
            src.x = (img.w - src.w) / 2;
        } else {
            src.h = std::max(1, int(float(img.w) / da));
            src.y = int(float(img.h - src.h) * align);
        }
        c.image(img, dst, opacity, Blend::Over, src);
    }

    // The soft shadow a shape casts, `radius` points of blur, `dy` down:
    // `shape` draws the shape (white) into a canvas at the box given.
    void cast(const std::string &key, Rect box, float radius, float dy, float opacity,
              const std::function<void(Canvas &, Rect)> &shape) {
        const int r = std::max(1, int(radius * sp.s));
        const std::string k = key + ":" + std::to_string(box.w) + "x" + std::to_string(box.h) +
                              ":" + std::to_string(r);
        auto it = v.cache_.find(k);
        if (it == v.cache_.end()) {
            Canvas tmp;
            tmp.resize(box.w + 4 * r, box.h + 4 * r, false);
            shape(tmp, {2 * r, 2 * r, box.w, box.h});
            // Where the shape is opaque, the same shape drawn over the shadow
            // right after it (every caller does) leaves nothing of it: per
            // row, the run through its middle that is.
            std::vector<std::pair<int, int>> &cover = v.covered_[k];
            cover.assign(size_t(tmp.height()), {0, 0});
            for (int y = 0; y < tmp.height(); ++y) {
                const uint8_t *row = tmp.pixels() + size_t(y) * size_t(tmp.width()) * 4;
                int a = tmp.width() / 2, b = a;
                if (row[size_t(a) * 4] != 255)
                    continue;
                while (a > 0 && row[size_t(a - 1) * 4] == 255)
                    --a;
                while (b + 1 < tmp.width() && row[size_t(b + 1) * 4] == 255)
                    ++b;
                cover[size_t(y)] = {a, b + 1};
            }
            tmp.blur({0, 0, tmp.width(), tmp.height()}, std::max(1, r / 2));
            Image img;
            img.w = tmp.width();
            img.h = tmp.height();
            img.px.assign(size_t(img.w) * size_t(img.h) * 4, 0);
            for (size_t i = 0; i < size_t(img.w) * size_t(img.h); ++i)
                img.px[i * 4 + 3] = tmp.pixels()[i * 4];
            it = v.cache_.emplace(k, std::move(img)).first;
        }
        const int oy = int(std::lround(dy * sp.s));
        const Image &img = it->second;
        const int x0 = box.x - 2 * r, y0 = box.y - 2 * r + oy;
        const std::vector<std::pair<int, int>> &cover = v.covered_[k];
        // Row by row, around what the shape covers there: the shadow's row y
        // lies under the shape's row y + oy. A dialog's shadow is about the
        // screen's size: its rows on a few cores.
        const auto rows = [&](int ya, int yb) {
            for (int y = ya; y < yb; ++y) {
                const int ty = y + oy;
                std::pair<int, int> skip{0, 0};
                if (ty >= 0 && size_t(ty) < cover.size())
                    skip = cover[size_t(ty)];
                if (skip.second <= skip.first) {
                    c.image(img, {x0, y0 + y, img.w, 1}, int(255 * opacity), Blend::Over,
                            {0, y, img.w, 1});
                    continue;
                }
                if (skip.first > 0)
                    c.image(img, {x0, y0 + y, skip.first, 1}, int(255 * opacity), Blend::Over,
                            {0, y, skip.first, 1});
                if (skip.second < img.w)
                    c.image(img, {x0 + skip.second, y0 + y, img.w - skip.second, 1},
                            int(255 * opacity), Blend::Over, {skip.second, y, img.w - skip.second, 1});
            }
        };
        if (int64_t(img.w) * img.h >= 256 * 1024)
            Canvas::parallel_rows(0, img.h, rows);
        else
            rows(0, img.h);
    }
    // A picture's shape in white, for its shadow.
    const Image &white(const Image &img) {
        auto it = v.white_.find(&img);
        if (it != v.white_.end() && it->second.w == img.w && it->second.h == img.h)
            return it->second;
        Image w = img;
        for (size_t i = 0; i < w.px.size(); i += 4)
            w.px[i] = w.px[i + 1] = w.px[i + 2] = w.px[i + 3];
        return v.white_[&img] = std::move(w);
    }
};

namespace {

using Ui = View::Ui;

// ---------------------------------------------------------------------------
// The game's look
// ---------------------------------------------------------------------------

enum class Kind { Large, Small, Dialog };

struct ButtonMetrics {
    float font, height, min_width;
    int v, h; // cap insets, the design's border-image slices
    Tex normal, highlight, pushed, disabled;
};

ButtonMetrics metrics(Kind k) {
    switch (k) {
    case Kind::Large:
        return {21,
                58,
                184,
                20,
                24,
                Tex::Button,
                Tex::ButtonHighlight,
                Tex::ButtonPushed,
                Tex::ButtonDisabled};
    case Kind::Small:
        return {14,
                38,
                130,
                14,
                18,
                Tex::SmallButton,
                Tex::SmallButtonHighlight,
                Tex::SmallButtonPushed,
                Tex::SmallButtonDisabled};
    default:
        return {16,
                50,
                140,
                20,
                22,
                Tex::OkButton,
                Tex::OkButtonHighlight,
                Tex::OkButtonPushed,
                Tex::OkButtonDisabled};
    }
}

Style button_style(Kind k) {
    return {Face::Label, metrics(k).font, skin_color::gold};
}

float button_width(const Ui &u, Kind k, const std::string &label) {
    const ButtonMetrics m = metrics(k);
    return std::max(m.min_width, u.width(label, button_style(k)) + 2 * float(m.h));
}

// The game's button: its face for the state, its Highlight added on hover;
// `height` and `size` (0: the kind's own) stretch it and its words.
void skin_button(Ui &u, Kind k, float x, float y, float w, const std::string &label,
                 const std::string &key, std::function<void()> action, bool enabled = true,
                 float height = 0, float size = 0) {
    ButtonMetrics m = metrics(k);
    if (height > 0)
        m.height = height;
    const Skin &skin = *u.skin;
    const bool hover = enabled && u.hovered(key), down = enabled && u.pressed(key);
    const Tex face = !enabled ? m.disabled : down ? m.pushed : m.normal;
    u.nine(skin[face], x, y, w, m.height, m.v, m.h, m.v, m.h);
    if (hover && !down)
        u.nine(skin[m.highlight], x, y, w, m.height, m.v, m.h, m.v, m.h, 255, Blend::Add);
    Style st = button_style(k);
    if (size > 0)
        st.size = size;
    st.color = !enabled ? skin_color::gold_disabled
               : hover  ? skin_color::gold_hover
                        : skin_color::gold;
    st.shadow = skin_color::gold_shadow;
    const std::string text = u.fit(label, st, w - 2 * float(m.h));
    const float ty = y + (m.height - u.line(st)) / 2 + (down ? 1 : 0);
    u.say(x, ty, text, st, w, 0.5f);
    u.hit(x, y, w, m.height, key, std::move(action), enabled);
}

// A brown rule that fades out at both ends.
void divider(Ui &u, float x, float y, float w) {
    const Color c = skin_color::brown;
    u.c.gradient(u.sp.r(x, y, w, 2), {{0, alpha(c, 0)}, {0.5f, alpha(c, 0.55f)}, {1, alpha(c, 0)}},
                 true);
}

// The flat look's stand-in for a game's splash before its files are here.
void placeholder(Canvas &c, Rect r, Color accent) {
    c.gradient(r, {{0, alpha(accent, 0.35f)}, {1, theme::ink}});
    c.fill(r, alpha(theme::ink, 0)); // the gradient lies over what was there
    c.radial(r, float(r.x) + float(r.w) * 0.5f, float(r.y) + float(r.h) * 0.25f,
             260.0f * float(r.h) / 400.0f, alpha(accent, 0.45f), alpha(accent, 0));
}

// The selected game's splash in the dark-box frame.
void skin_art(Ui &u, const Entry &e, float x, float y, float w, float h) {
    const Skin &skin = *u.skin;
    const Rect box = u.sp.r(x, y, w, h);
    u.c.shadow({box.x, box.y + int(10 * u.sp.s), box.w, box.h}, int(15 * u.sp.s),
               rgbf(0, 0, 0, 0.55f));
    u.c.fill(box, rgb(0x120a05));
    const Rect inner = u.sp.r(x + 8, y + 8, w - 16, h - 16);
    if (e.art)
        u.cover(*e.art, inner, 0);
    else
        placeholder(u.c, inner, theme::accent(e.spec.accent));
    u.nine(skin[Tex::DarkBox], x, y, w, h, 8, 8, 8, 8, 255, Blend::Over, false);
}

void skin_soon_tag(Ui &u, float x, float y, const std::string &label) {
    const Style st{Face::Label, 11, skin_color::gold, 0.9f, true};
    const float w = u.width(label, st) + 20, h = u.line(st) + 10;
    u.nine((*u.skin)[Tex::DarkBox], x, y, w, h, 6, 6, 6, 6);
    u.say(x + 10, y + 5, label, st);
}

float soon_tag_width(const Ui &u, const std::string &label) {
    return u.width(label, {Face::Label, 11, skin_color::gold, 0.9f, true}) + 20;
}

// A setting's choice: the options page's check box and its name.
float check_width(const Ui &u, const std::string &title, float size) {
    return 27 + 12 + u.width(title, {Face::Menu, size});
}

float check_height(const Ui &u, float size) {
    return std::max(25.0f, u.line({Face::Menu, size})) + 8;
}

void skin_check(Ui &u, float x, float y, const std::string &title, bool on, float size,
                const std::string &key, std::function<void()> action) {
    const Skin &skin = *u.skin;
    const float h = check_height(u, size);
    const Image &box = skin[on ? Tex::CheckOn : Tex::CheckOff];
    u.picture(box, x, y + (h - 25) / 2, float(box.w), 25);
    const Style st{Face::Menu, size, u.hovered(key) ? skin_color::navy_hover : skin_color::navy};
    u.say(x + 27 + 12, y + (h - u.line(st)) / 2, title, st);
    u.hit(x, y, check_width(u, title, size), h, key, std::move(action));
}

// The selected game on its parchment strip, with Play and the folder
// actions; its height (drawn only with `draw`).
float skin_details(Ui &u, const Entry &e, float x, float y, float w, bool draw) {
    const StatusInfo info = status_info(e);
    const auto status = skin_status(e);
    const float iw = w - 80, text_w = std::min(iw, 690.0f);
    float cy = y + 32;
    std::vector<std::string> meta_parts = {e.spec.subtitle.text(), e.spec.year};
    if (!e.spec.version.empty())
        meta_parts.push_back(t("version") + " " + e.spec.version);
    const Style meta{Face::Label, 12, skin_color::brown, 1.7f, true};
    const std::string meta_text = joined(meta_parts, "  ·  ");
    std::vector<std::function<void()>> paint;
    if (draw && !meta_text.empty())
        u.say(x + 40, cy, u.fit(meta_text, meta, iw), {Face::Label, 12, skin_color::brown, 1.7f});
    cy += u.line(meta) + 8;
    const Style title = u.shrink(e.spec.title.text(), {Face::Menu, 38, skin_color::navy}, iw, 0.6f);
    if (draw)
        u.say(x + 40, cy, u.fit(e.spec.title.text(), title, iw), title);
    cy += u.line(title);
    if (const std::string blurb = e.spec.blurb.text(); !blurb.empty()) {
        const Style st{Face::Body, 15, skin_color::ink, 0, false, 3};
        const auto ls = u.wrap(blurb, st, text_w);
        cy += 8;
        if (draw)
            u.lines(x + 40, cy, text_w, ls, st);
        cy += u.height(ls.size(), st);
    }
    if (!e.can_play() && !info.detail.empty()) {
        const Style st{Face::Body, 13, skin_color::ink_muted};
        const auto ls = u.wrap(info.detail, st, text_w);
        cy += 8;
        if (draw)
            u.lines(x + 40, cy, text_w, ls, st);
        cy += u.height(ls.size(), st);
    }
    cy += 8 + 6 + 8;
    // The buttons, then the state at the trailing edge.
    std::string primary;
    std::function<void()> act;
    bool enabled = true;
    Model &m = u.m;
    if (installs(e)) {
        primary = t("installFromGog");
        act = [&m] { install_start(m); };
    } else if (e.interrupted()) {
        primary = t("resumeInstall");
        act = [&m] { m.resume_install(); };
    } else {
        primary = e.playable_here ? t("play") : t("portInTheWorks");
        act = [&m] { m.play(); };
        enabled = e.can_play();
    }
    const float pw = button_width(u, Kind::Large, primary);
    const float fw = button_width(u, Kind::Small, t("chooseFolder"));
    const bool saves = !m.profile_dir().empty() && Model::can_reveal();
    const float sw = saves ? button_width(u, Kind::Small, t("saves")) : 0;
    const Style label{Face::Label, 13, status.second};
    const Style mono{Face::Mono, 12, skin_color::ink_muted};
    const bool path = e.can_play() && !e.root.empty();
    const float status_h = u.line(label) + (path ? 2 + u.line(mono) : 0);
    const float row_h = std::max(58.0f, status_h);
    if (draw) {
        float bx = x + 40;
        const float by = cy + (row_h - 58) / 2;
        skin_button(u, Kind::Large, bx, by, pw, primary, "primary", act, enabled);
        if (enabled)
            u.v.default_action_ = act;
        bx += pw + 12;
        skin_button(u, Kind::Small, bx, cy + (row_h - 38) / 2, fw, t("chooseFolder"), "folder",
                    [&m] { m.pick_folder(); });
        bx += fw + 12;
        if (saves) {
            skin_button(u, Kind::Small, bx, cy + (row_h - 38) / 2, sw, t("saves"), "saves",
                        [&m] { m.reveal_saves(); });
            bx += sw + 12;
        }
        const float right = x + 40 + iw, room = std::max(40.0f, right - (bx + 8));
        float sy = cy + (row_h - status_h) / 2;
        u.say(right - room, sy, u.fit(status.first, label, room), label, room, 1);
        sy += u.line(label) + 2;
        if (path) {
            const std::string where = u.fit(location(e.root), mono, room, Cut::Middle);
            const Style shown{Face::Mono, 12,
                              u.hovered("path") ? skin_color::ink : skin_color::ink_muted};
            u.say(right - room, sy, where, shown, room, 1);
            const float pw2 = u.width(where, mono);
            u.hit(right - pw2, sy, pw2, u.line(mono), "path", [&m] { m.reveal_selected(); });
        }
    }
    cy += row_h + 32;
    return std::max(264.0f, cy - y);
}

// The campaign scroll: the games, then the menu.
void skin_scroll(Ui &u, float x, float y, float w, float h) {
    const Skin &skin = *u.skin;
    Model &m = u.m;
    const Rect box = u.sp.r(x, y, w, h);
    u.cast("scroll", box, 16, 12, 0.55f, [&](Canvas &c, Rect r) {
        c.nine_slice(u.white(skin[Tex::Scroll]), r, 34, 14, 46, 14, u.sp.s);
    });
    u.nine(skin[Tex::Scroll], x, y, w, h, 34, 14, 46, 14);
    const float ix = x + 28, iw = w - 56;
    float cy = y + 40 + 8;
    const Style caps{Face::Caps, 15, skin_color::brown, 3, true};
    u.say(ix + 16, cy, u.fit(t("chooseGame"), caps, iw - 32),
          {Face::Caps, 15, skin_color::brown, 3});
    cy += u.line(caps) + 10;
    for (const Entry &e : m.entries()) {
        // Not installed (or, with its files here, not playable in this app).
        const bool soon =
            e.state.kind == GameState::NotFound || (!e.playable_here && !e.interrupted());
        const std::string tag =
            e.state.kind == GameState::NotFound ? t("notFound") : t("portInTheWorks");
        const float tag_w = soon ? soon_tag_width(u, tag) + 10 : 0;
        const std::string key = "game:" + e.spec.id;
        Style title{Face::Menu, 27, soon ? skin_color::soon : skin_color::navy};
        const float title_w = iw - 32 - tag_w;
        // One line where three quarters of the size or more fits it beside
        // the tag (the common faces standing in for Cormorant run wider),
        // two otherwise.
        if (u.width(e.spec.title.text(), title) * 0.75f <= title_w)
            title = u.shrink(e.spec.title.text(), title, title_w, 0.75f);
        std::vector<std::string> tl = u.wrap(e.spec.title.text(), title, title_w);
        if (tl.size() > 2) {
            tl.resize(2);
            tl[1] = u.fit(tl[1] + "…", title, title_w);
        }
        const Style sub{Face::MenuLight, 17, skin_color::ink_soft};
        const std::string sub_text = joined({e.spec.subtitle.text(), e.spec.year}, " · ");
        const float row_h = 10 + u.height(tl.size(), title) + 2 + u.line(sub) + 12;
        const bool selected = e.spec.id == m.selected_id();
        // Both are light the game adds onto the scroll; the selection softer
        // than in the game, whose list sits on a darker panel.
        if (selected)
            u.picture(skin[Tex::RowSelected], ix, cy, iw, row_h, 102, Blend::Add);
        else if (u.hovered(key))
            u.picture(skin[Tex::RowHover], ix, cy, iw, row_h, 255, Blend::Add);
        u.lines(ix + 16, cy + 10, title_w, tl, title);
        if (soon) {
            const float lw = u.width(tl.empty() ? "" : tl.back(), title);
            skin_soon_tag(u, ix + 16 + lw + 10,
                          cy + 10 + u.height(tl.size(), title) - u.line(title) +
                              (u.line(title) - u.line({Face::Label, 11}) - 10) / 2,
                          tag);
        }
        u.say(ix + 16, cy + 10 + u.height(tl.size(), title) + 2, u.fit(sub_text, sub, iw - 32),
              sub);
        const std::string id = e.spec.id;
        u.hit(ix, cy, iw, row_h, key, [&m, id] { m.select(id); });
        cy += row_h;
    }
    // The menu at the bottom of the scroll.
    struct Link {
        std::string title, key;
        std::function<void()> action;
    };
    View &v = u.v;
    const std::vector<Link> links = {
        {t("installFromGog"), "menu:install", [&m] { install_start(m); }},
        {t("settings"), "menu:settings", [&v] { v.key(SDLK_COMMA, SDL_KMOD_CTRL); }},
        {t("quit"), "menu:quit", [&m] { m.quit(); }}};
    const Style link{Face::Menu, 25, skin_color::navy};
    const float link_h = u.line(link) + 8;
    float ly = y + h - 50 - float(links.size()) * link_h;
    divider(u, ix + 16, ly - 12, iw - 32);
    for (const Link &l : links) {
        const bool hover = u.hovered(l.key);
        Style st = link;
        st.color = hover ? skin_color::navy_hover : skin_color::navy;
        const std::string text = u.fit(l.title, st, iw - 32);
        if (hover) // a warm glow round the hovered line
            for (int dx = -1; dx <= 1; ++dx)
                for (int dy = -1; dy <= 1; ++dy)
                    if (dx || dy)
                        u.say(ix + 16 + float(dx) * 1.5f, ly + 4 + float(dy) * 1.5f, text,
                              {Face::Menu, 25, rgbf(1, 0.925f, 0.667f, 0.35f)});
        u.say(ix + 16, ly + 4, text, st);
        u.hit(ix, ly, iw, link_h, l.key, l.action);
        ly += link_h;
    }
}

// The tagline and version, the search under way and the legal line; its height.
float skin_footer(Ui &u, float x, float y, float w, bool draw) {
    const std::string tagline = joined({u.m.config().tagline.text(), version_text()}, " · ");
    const Style tag{Face::Menu, 19, skin_color::cream, 0, false, 0, rgbf(0, 0, 0)};
    const Style searching{Face::Body, 13, skin_color::legal, 0, false, 0, rgbf(0, 0, 0)};
    const Style legal{Face::Label, 11, skin_color::legal, 0, false, 1, rgbf(0, 0, 0)};
    const std::string legal_text =
        u.m.config().legal.empty() ? t("defaultLegal") : u.m.config().legal.text();
    float used = u.width(tagline, tag) + 24;
    if (u.m.scanning())
        used += u.width(t("searching"), searching) + 24;
    const float legal_w = std::clamp(w - used, 220.0f, 420.0f);
    const auto ls = u.wrap(legal_text, legal, legal_w);
    const float lh = u.height(ls.size(), legal);
    const float h = std::max(u.line(tag), lh);
    if (draw) {
        // The last lines' baselines meet.
        const float base = y + h - (lh > 0 ? u.line(legal) - ascent(u.font(legal)) / u.sp.s : 0);
        const float tag_top = base - ascent(u.font(tag)) / u.sp.s;
        const float tag_w = std::max(0.0f, w - legal_w - 24);
        u.say(x, tag_top, u.fit(tagline, tag, tag_w), tag);
        if (u.m.scanning()) {
            const float sx = x + u.width(tagline, tag) + 24, room = w - legal_w - 24 - (sx - x);
            if (room > 40)
                u.say(sx, base - ascent(u.font(searching)) / u.sp.s,
                      u.fit(t("searching"), searching, room), searching);
        }
        u.lines(x + w - legal_w, y + h - lh, legal_w, ls, legal, 1);
    }
    return h;
}

// Laid out at no less than 1200 x 760 and scaled down to fit (Look).
void skin_wide(Ui &u) {
    const Skin &skin = *u.skin;
    Model &m = u.m;
    const float W = u.look.width, H = u.look.height;
    const float content = W - 76, right = 392;
    const float left = std::max(300.0f, std::min(900.0f, content - right - 36));
    const float x0 = 40 + std::max(0.0f, (content - (left + 36 + right)) / 2);
    const float top = 28, bottom = H - 16;
    // The game's logo, cut to its opaque pixels, fitted at the leading edge.
    const Image &logo = skin[Tex::Logo];
    float logo_h = 0;
    if (!logo.empty()) {
        const float k = std::min(384.0f / float(logo.w), 101.0f / float(logo.h));
        const float lw = float(logo.w) * k;
        logo_h = float(logo.h) * k;
        const Rect box = u.sp.r(x0, top, lw, logo_h);
        u.cast("logo", box, 8, 4, 0.6f, [&](Canvas &c, Rect r) { c.image(u.white(logo), r); });
        u.c.image(logo, box);
    }
    float y = top + logo_h + 21;
    const Entry *e = m.selected();
    const float footer_h = skin_footer(u, x0 + 8, 0, left - 16, false);
    if (e) {
        const float details_h = skin_details(u, *e, x0, 0, left, false);
        const float art_h = std::max(120.0f, bottom - footer_h - 14 - details_h - 14 - y);
        skin_art(u, *e, x0 + 8, y, left - 16, art_h);
        y += art_h + 14;
        const Rect box = u.sp.r(x0, y, left, details_h);
        u.cast("parchment", box, 14, 10, 0.5f, [&](Canvas &c, Rect r) {
            c.nine_slice(u.white(skin[Tex::Parchment]), r, 22, 22, 22, 22, u.sp.s);
        });
        u.nine(skin[Tex::Parchment], x0, y, left, details_h, 22, 22, 22, 22);
        skin_details(u, *e, x0, y, left, true);
        y += details_h + 14;
    } else {
        y = bottom - footer_h;
    }
    skin_footer(u, x0 + 8, y, left - 16, true);
    skin_scroll(u, x0 + left + 36, top + 6, right, bottom - top - 6);
}

// The sky behind the game's 3D main menu (the blurred splash where there is
// none), darkening to the bottom: one picture per window size.
void skin_backdrop(Ui &u, const Entry *e) {
    const Skin &skin = *u.skin;
    const Image *art = e && e->art ? e->art.get() : nullptr;
    char key[160];
    snprintf(key, sizeof key, "backdrop:%dx%d:%p:%p:%s", u.c.width(), u.c.height(),
             static_cast<const void *>(&skin),
             skin.has(Tex::Sky) ? nullptr : static_cast<const void *>(art),
             skin.has(Tex::Sky) || !e ? "" : e->spec.id.c_str());
    auto it = u.v.cache_.find(key);
    if (it == u.v.cache_.end()) {
        for (auto old = u.v.cache_.begin(); old != u.v.cache_.end();)
            old =
                old->first.compare(0, 9, "backdrop:") == 0 ? u.v.cache_.erase(old) : std::next(old);
        Canvas tmp;
        tmp.resize(u.c.width(), u.c.height(), false);
        const Rect all{0, 0, tmp.width(), tmp.height()};
        tmp.clear(skin_color::night);
        Ui t2{u.v, tmp, u.m, u.density, u.sp, u.look, u.skin};
        if (skin.has(Tex::Sky)) {
            t2.cover(skin[Tex::Sky], all, 0.5f);
        } else if (e) {
            // The selected game's splash blurred, its placeholder before its
            // files are here.
            if (art)
                t2.cover(*art, all, 0.5f, 204);
            else
                placeholder(tmp, all, alpha(theme::accent(e->spec.accent), 0.8f));
            tmp.blur(all, int(20 * u.density));
        }
        const float H = float(tmp.height());
        tmp.gradient(all, {{0, rgbf(0.08f, 0.04f, 0.016f, 0)},
                           {0.45f, rgbf(0.08f, 0.04f, 0.016f, 0.25f)},
                           {1, rgbf(0.07f, 0.035f, 0.012f, 0.92f)}});
        (void)H;
        Image img;
        img.w = tmp.width();
        img.h = tmp.height();
        img.px.assign(tmp.pixels(), tmp.pixels() + size_t(img.w) * size_t(img.h) * 4);
        for (size_t i = 3; i < img.px.size(); i += 4)
            img.px[i] = 255;
        it = u.v.cache_.emplace(key, std::move(img)).first;
    }
    u.c.image(it->second, {0, 0, u.c.width(), u.c.height()});
}

// The options screen's scroll bar track, filled with gold up to `fraction`.
void skin_track(Ui &u, float x, float y, float w, double fraction) {
    u.nine((*u.skin)[Tex::Track], x, y, w, 24, 10, 12, 10, 12);
    const float fw = std::max(8.0f, (w - 12) * float(std::clamp(fraction, 0.0, 1.0)));
    u.c.rounded(u.sp.r(x + 6, y + 7, fw, 10), int(3 * u.sp.s),
                {{0, rgb(0xffe08a)}, {0.5f, rgb(0xe7a93a)}, {1, rgb(0x9b5d14)}});
}

const char *phase_key(Progress::Phase p) {
    switch (p) {
    case Progress::Copying:
        return "phaseCopying";
    case Progress::Checking:
        return "phaseChecking";
    case Progress::Extracting:
        return "phaseUnpacking";
    case Progress::Verifying:
        return "phaseVerifying";
    case Progress::Downloading:
        return "phaseDownloading";
    default:
        return "phasePatching";
    }
}

// Copying or installing, in the game's ornate dialog, the installer's name
// under it; laid out in a 900 x 460 box.
void skin_progress(Ui &u, const Progress &p) {
    const Skin &skin = *u.skin;
    Model &m = u.m;
    const Style name{Face::MenuLight, 19, skin_color::cream, 0, false, 0, rgbf(0, 0, 0)};
    const float y0 = (460 - (394 + 20 + u.line(name))) / 2, x0 = 135;
    const Rect box = u.sp.r(x0, y0, 630, 394);
    u.c.shadow({box.x + box.w / 12, box.y + int(18 * u.sp.s), box.w * 5 / 6, box.h * 5 / 6},
               int(15 * u.sp.s), rgbf(0, 0, 0, 0.6f));
    u.picture(skin[Tex::Dialog], x0, y0, 630, 394);
    const std::string title = p.phase == Progress::Copying ? t("importTitle") : t("installTitle");
    const Style ts = u.shrink(title, {Face::Menu, 28, skin_color::navy}, 518, 0.6f);
    u.say(x0 + 56, y0 + 50 + (48 - u.line(ts)) / 2, u.fit(title, ts, 518), ts, 518, 0.5f);
    // The icon, then the phase, the file, the bar and the counts.
    const bool icon = skin.has(Tex::MessageIcon);
    const float cx = x0 + 60 + 10 + (icon ? 104 + 14 : 0), cw = x0 + 60 + 510 - 20 - cx;
    const Style phase{Face::Menu, 22, skin_color::dialog_text};
    const Style current{Face::Body, 13, skin_color::dialog_soft};
    const Style counts{Face::Label, 12, skin_color::gold};
    const float stack = u.line(phase) + 8 + u.line(current) + 8 + 24 + 8 + u.line(counts);
    const float sy = y0 + 104 + (158 - stack) / 2;
    if (icon)
        u.picture(skin[Tex::MessageIcon], x0 + 70, y0 + 104 + (158 - 107) / 2, 104, 107);
    u.say(cx, sy, u.fit(t(phase_key(p.phase)), phase, cw), phase);
    u.say(cx, sy + u.line(phase) + 8,
          u.fit(p.current.empty() ? " " : p.current, current, cw, Cut::Middle), current);
    const float ty = sy + u.line(phase) + 8 + u.line(current) + 8;
    skin_track(u, cx, ty, cw, p.fraction());
    const std::string pct = std::to_string(int(std::lround(p.fraction() * 100))) + "%";
    u.say(cx, ty + 32,
          u.fit(file_of(p.files_done, p.files_total) + " · " +
                    progress_of(p.bytes_done, p.bytes_total),
                counts, cw - u.width(pct, counts) - 12),
          counts);
    u.say(cx, ty + 32, pct, counts, cw, 1);
    const float bw = button_width(u, Kind::Dialog, t("cancel"));
    auto cancel = [&m] { m.cancel_import(); };
    skin_button(u, Kind::Dialog, x0 + 56 + (518 - bw) / 2, y0 + 280, bw, t("cancel"), "cancel",
                cancel);
    u.v.cancel_action_ = cancel;
    u.say(0, y0 + 394 + 20, u.fit(p.name, name, 900, Cut::Middle), name, 900, 0.5f);
}

// ---------------------------------------------------------------------------
// The flat look
// ---------------------------------------------------------------------------

// The selected game's art, blurred and darkened behind everything.
void flat_backdrop(Ui &u, const Entry *e) {
    char key[160];
    snprintf(key, sizeof key, "flat:%dx%d:%p:%s", u.c.width(), u.c.height(),
             e && e->art ? static_cast<const void *>(e->art.get()) : nullptr,
             e ? e->spec.accent.c_str() : "");
    auto it = u.v.cache_.find(key);
    if (it == u.v.cache_.end()) {
        for (auto old = u.v.cache_.begin(); old != u.v.cache_.end();)
            old = old->first.compare(0, 5, "flat:") == 0 ? u.v.cache_.erase(old) : std::next(old);
        Canvas tmp;
        tmp.resize(u.c.width(), u.c.height(), false);
        const Rect all{0, 0, tmp.width(), tmp.height()};
        const float W = float(all.w), H = float(all.h), d = u.density;
        tmp.clear(theme::ink);
        if (e && e->art) {
            Ui t2{u.v, tmp, u.m, u.density, u.sp, u.look, nullptr};
            t2.cover(*e->art, all, 0.5f, 217);
            tmp.blur(all, int(23 * d));
        } else if (e) {
            // No art before the game's files are here: only the game's colour
            // as a glow from above.
            const Color a = theme::accent(e->spec.accent);
            tmp.radial(all, W / 2, 0, 700 * d, alpha(a, 0.28f), alpha(a, 0));
        }
        tmp.gradient(all, {{0, alpha(theme::ink, 0.35f)},
                           {0.5f, alpha(theme::ink, 0.80f)},
                           {1, alpha(theme::ink, 0.96f)}});
        tmp.radial(all, W / 2, H / 2, 900 * d, alpha(theme::ink, 0), alpha(theme::ink, 0.7f));
        Image img;
        img.w = tmp.width();
        img.h = tmp.height();
        img.px.assign(tmp.pixels(), tmp.pixels() + size_t(img.w) * size_t(img.h) * 4);
        for (size_t i = 3; i < img.px.size(); i += 4)
            img.px[i] = 255;
        it = u.v.cache_.emplace(key, std::move(img)).first;
    }
    u.c.image(it->second, {0, 0, u.c.width(), u.c.height()});
}

// A game's picture with its corners rounded (and, for the card, the gradient
// that carries its title): made once per size.
const Image &rounded_picture(Ui &u, const Entry &e, Rect r, float radius, bool card) {
    char key[200];
    snprintf(key, sizeof key, "%s:%s:%p:%dx%d", card ? "card" : "thumb", e.spec.id.c_str(),
             static_cast<const void *>(e.art.get()), r.w, r.h);
    auto it = u.v.cache_.find(key);
    if (it != u.v.cache_.end())
        return it->second;
    Canvas tmp;
    tmp.resize(r.w, r.h, false);
    const Rect all{0, 0, r.w, r.h};
    tmp.clear(theme::ink);
    if (e.art) {
        Ui t2{u.v, tmp, u.m, u.density, u.sp, u.look, nullptr};
        t2.cover(*e.art, all, 0);
    } else {
        placeholder(tmp, all, theme::accent(e.spec.accent));
    }
    if (card)
        tmp.gradient(all, {{0, alpha(theme::ink, 0)},
                           {0.35f, alpha(theme::ink, 0)},
                           {0.68f, alpha(theme::ink, 0.6f)},
                           {1, alpha(theme::ink, 0.94f)}});
    // The mask: a rounded box drawn white on black.
    Canvas mask;
    mask.resize(r.w, r.h, false);
    mask.rounded(all, int(radius * u.sp.s), {255, 255, 255, 255});
    Image img;
    img.w = r.w;
    img.h = r.h;
    img.px.resize(size_t(r.w) * size_t(r.h) * 4);
    for (size_t i = 0; i < size_t(r.w) * size_t(r.h); ++i) {
        const int a = mask.pixels()[i * 4];
        for (int k = 0; k < 3; ++k)
            img.px[i * 4 + size_t(k)] = uint8_t(tmp.pixels()[i * 4 + size_t(k)] * a / 255);
        img.px[i * 4 + 3] = uint8_t(a);
    }
    return u.v.cache_.emplace(key, std::move(img)).first->second;
}

void status_chip(Ui &u, float x, float y, const StatusInfo &info) {
    const Style st{Face::SansBold, 11, info.color, 0.6f, true};
    const float w = 8 + 6 + 5 + u.width(info.label, st) + 8, h = u.line(st) + 8;
    const Rect r = u.sp.r(x, y, w, h);
    u.c.rounded(r, r.h / 2, alpha(info.color, 0.14f));
    u.c.rounded(r, r.h / 2, alpha(info.color, 0.35f), std::max(1, int(0.5f * u.sp.s)));
    u.c.rounded(u.sp.r(x + 8, y + h / 2 - 3, 6, 6), int(3 * u.sp.s), info.color);
    u.say(x + 8 + 6 + 5, y + 4, info.label, st);
}

float chip_height(const Ui &u) {
    return u.line({Face::SansBold, 11}) + 8;
}

void gold_button(Ui &u, float x, float y, float w, const std::string &label, const std::string &key,
                 std::function<void()> action, bool enabled = true, float height = 52) {
    const bool down = enabled && u.pressed(key);
    const Rect r = u.sp.r(x, y + (down ? 1 : 0), w, height);
    if (enabled)
        u.c.shadow({r.x + r.h / 2, r.y + int(4 * u.sp.s), r.w - r.h, r.h}, int(18 * u.sp.s),
                   alpha(theme::gold, down ? 0.15f : 0.4f));
    if (enabled)
        u.c.rounded(r, r.h / 2,
                    {{0, rgbf(0.98f, 0.86f, 0.58f)}, {0.5f, theme::gold}, {1, theme::gold_deep}});
    else
        u.c.rounded(r, r.h / 2, {{0, rgbf(0.42f, 0.42f, 0.42f)}, {1, rgbf(0.30f, 0.30f, 0.30f)}});
    u.c.rounded(r, r.h / 2, rgbf(1, 1, 1, enabled ? 0.3f : 0.1f), 1);
    const Style st{Face::SerifBold, 19, alpha(theme::ink, enabled ? 0.92f : 0.5f), 1.2f};
    u.say(x, y + (height - u.line(st)) / 2 + (down ? 1 : 0), u.fit(label, st, w - 40), st, w, 0.5f);
    u.hit(x, y, w, height, key, std::move(action), enabled);
}

float gold_width(const Ui &u, const std::string &label) {
    return u.width(label, {Face::SerifBold, 19, theme::ink, 1.2f}) + 68;
}

void ghost_button(Ui &u, float x, float y, float w, const std::string &label,
                  const std::string &key, std::function<void()> action, float height = 34,
                  float size = 13) {
    const bool down = u.pressed(key);
    const Rect r = u.sp.r(x, y, w, height);
    u.c.rounded(r, std::min(r.h / 2, int(17 * u.sp.s)),
                rgbf(1, 1, 1,
                     down             ? 0.14f
                     : u.hovered(key) ? 0.10f
                                      : 0.07f));
    u.c.rounded(r, std::min(r.h / 2, int(17 * u.sp.s)), theme::stroke, 1);
    const Style st{Face::Sans, size, alpha(theme::text, down ? 0.6f : 0.88f)};
    u.say(x, y + (height - u.line(st)) / 2, u.fit(label, st, w - 16), st, w, 0.5f);
    u.hit(x, y, w, height, key, std::move(action));
}

float ghost_width(const Ui &u, const std::string &label) {
    return u.width(label, {Face::Sans, 13}) + 28;
}

// The app's name and tagline over the list.
float wordmark(Ui &u, float x, float y, float w, bool draw) {
    const Style title{Face::SerifBold, 22, rgbf(0.95f, 0.82f, 0.55f), 2.5f, true};
    const Style tag{Face::SansBold, 11, theme::faint, 1.4f, true};
    const std::string tagline = u.m.config().tagline.text();
    if (draw) {
        u.say(x, y, u.fit(u.m.title(), title, w), {Face::SerifBold, 22, title.color, 2.5f});
        if (!tagline.empty())
            u.say(x, y + u.line(title) + 4, u.fit(tagline, tag, w),
                  {Face::SansBold, 11, theme::faint, 1.4f});
    }
    return u.line(title) + (tagline.empty() ? 0 : 4 + u.line(tag));
}

// The flat list's row: the splash, the title and the state.
float flat_row(Ui &u, const Entry &e, float x, float y, float w, bool draw) {
    const Style title{Face::SerifBold, 15, theme::text};
    const float tx = x + 10 + 76 + 14, tw = w - (tx - x) - 10;
    auto tl = u.wrap(e.spec.title.text(), title, tw);
    if (tl.size() > 2)
        tl.resize(2);
    const float text_h = u.height(tl.size(), title) + 5 + chip_height(u);
    const float h = 10 + std::max(56.0f, text_h) + 10;
    if (!draw)
        return h;
    Model &m = u.m;
    const bool selected = e.spec.id == m.selected_id();
    const Color accent = theme::accent(e.spec.accent);
    if (selected)
        u.c.rounded(u.sp.r(x, y, w, h), int(14 * u.sp.s), rgbf(1, 1, 1, 0.09f));
    else if (u.hovered("game:" + e.spec.id))
        u.c.rounded(u.sp.r(x, y, w, h), int(14 * u.sp.s), rgbf(1, 1, 1, 0.04f));
    const Rect thumb = u.sp.r(x + 10, y + (h - 56) / 2, 76, 56);
    u.c.image(rounded_picture(u, e, thumb, 8, false), thumb,
              e.state.kind == GameState::NotFound ? 150 : 255);
    u.c.rounded(thumb, int(8 * u.sp.s), selected ? alpha(accent, 0.8f) : theme::stroke,
                std::max(1, int(std::lround((selected ? 1.2f : 0.6f) * u.sp.s))));
    const float ty = y + (h - text_h) / 2;
    u.lines(tx, ty, tw, tl, title);
    status_chip(u, tx, ty + u.height(tl.size(), title) + 5, status_info(e));
    if (selected)
        u.c.rounded(u.sp.r(x - 1, y + h / 2 - 17, 3, 34), int(1.5f * u.sp.s), accent);
    const std::string id = e.spec.id;
    u.hit(x, y, w, h, "game:" + id, [&m, id] { m.select(id); });
    return h;
}

// The large card: the splash, and over its foot the subtitle, the title, the
// year, the version and the state.
void hero_card(Ui &u, const Entry &e, float x, float y, float w, float h) {
    const Color accent = theme::accent(e.spec.accent);
    const Rect r = u.sp.r(x, y, w, h);
    u.c.shadow({r.x, r.y + int(16 * u.sp.s), r.w, r.h}, int(30 * u.sp.s), rgbf(0, 0, 0, 0.45f));
    u.c.image(rounded_picture(u, e, r, 22, true), r);
    u.c.rounded(r, int(22 * u.sp.s), alpha(accent, 0.45f), 1);
    // From the bottom up.
    const StatusInfo info = status_info(e);
    float by = y + h - 24 - chip_height(u);
    float tx = x + 24;
    for (const std::string &tag : {e.spec.year, e.spec.version}) {
        if (tag.empty())
            continue;
        const Style st{Face::SansBold, 11, theme::dim};
        const float tw = u.width(tag, st) + 14;
        u.c.rounded(u.sp.r(tx, by + (chip_height(u) - u.line(st) - 6) / 2, tw, u.line(st) + 6),
                    int(5 * u.sp.s), rgbf(1, 1, 1, 0.08f));
        u.say(tx + 7, by + (chip_height(u) - u.line(st)) / 2, tag, st);
        tx += tw + 8;
    }
    status_chip(u, tx, by, info);
    const Style title = u.shrink(
        e.spec.title.text(), {Face::SerifBold, 34, theme::text, 0, false, 0, rgbf(0, 0, 0, 0.6f)},
        (w - 48) * 2, 0.6f);
    auto tl = u.wrap(e.spec.title.text(), title, w - 48);
    if (tl.size() > 2)
        tl.resize(2);
    by -= 6 + u.height(tl.size(), title);
    u.lines(x + 24, by, w - 48, tl, title);
    if (const std::string sub = e.spec.subtitle.text(); !sub.empty()) {
        const Style st{Face::SansBold, 12, accent, 2, true};
        by -= 6 + u.line(st);
        u.say(x + 24, by, u.fit(sub, st, w - 48), {Face::SansBold, 12, accent, 2});
    }
}

// The blurb and the state's advice (Details); its height.
float flat_details(Ui &u, const Entry &e, float x, float y, float w, bool draw) {
    const StatusInfo info = status_info(e);
    float cy = y;
    if (const std::string blurb = e.spec.blurb.text(); !blurb.empty()) {
        const Style st{Face::Sans, 15, theme::dim, 0, false, 3};
        const auto ls = u.wrap(blurb, st, w);
        if (draw)
            u.lines(x, cy, w, ls, st);
        cy += u.height(ls.size(), st) + 16;
    }
    // A path is cut in the middle; advice is read whole.
    const Style st =
        e.can_play() ? Style{Face::Mono, 12, theme::faint} : Style{Face::Sans, 13, theme::dim};
    std::vector<std::string> ls;
    if (e.can_play())
        ls = {u.fit(info.detail, st, w - 18, Cut::Middle)};
    else
        ls = u.wrap(info.detail, st, w - 18);
    if (draw) {
        u.c.rounded(u.sp.r(x, cy + (u.line(st) - 8) / 2, 8, 8), int(4 * u.sp.s), info.color);
        u.lines(x + 18, cy, w - 18, ls, st);
    }
    cy += u.height(ls.size(), st);
    return cy - y;
}

// Install, Resume install or Play, then the folder buttons (Actions); its height.
float flat_actions(Ui &u, const Entry &e, float x, float y, float w, bool draw) {
    Model &m = u.m;
    std::string label;
    std::function<void()> act;
    bool enabled = true;
    if (installs(e)) {
        label = t("installFromGog");
        act = [&m] { install_start(m); };
    } else if (e.interrupted()) {
        label = t("resumeInstall");
        act = [&m] { m.resume_install(); };
    } else {
        label = t("play");
        act = [&m] { m.play(); };
        enabled = e.can_play();
    }
    struct Ghost {
        std::string label, key;
        std::function<void()> action;
    };
    std::vector<Ghost> ghosts = {{t("chooseFolder"), "folder", [&m] { m.pick_folder(); }}};
    if (!e.root.empty() && Model::can_reveal())
        ghosts.push_back({t("showInFinder"), "reveal", [&m] { m.reveal_selected(); }});
    if (!m.profile_dir().empty() && Model::can_reveal())
        ghosts.push_back({t("saves"), "saves", [&m] { m.reveal_saves(); }});
    const float pw = gold_width(u, label);
    float gw = 0;
    for (const Ghost &g : ghosts)
        gw += ghost_width(u, g.label) + 10;
    const bool row = pw + 12 + gw <= w;
    if (draw) {
        gold_button(u, x, y, pw, label, "primary", act, enabled);
        if (enabled)
            u.v.default_action_ = act;
        float gx = row ? x + pw + 12 : x;
        const float gy = row ? y + 9 : y + 52 + 12;
        for (const Ghost &g : ghosts) {
            const float bw = ghost_width(u, g.label);
            ghost_button(u, gx, gy, bw, g.label, g.key, g.action);
            gx += bw + 10;
        }
    }
    return row ? 52 : 52 + 12 + 34;
}

void flat_wide(Ui &u) {
    Model &m = u.m;
    const float W = u.look.width, H = u.look.height;
    const float rail = std::min(340.0f, std::max(270.0f, W * 0.28f));
    const float panel = 30 + rail + 18;
    u.c.gradient(u.sp.r(0, 0, panel, H),
                 {{0, alpha(theme::ink, 0.75f)}, {1, alpha(theme::ink, 0.35f)}}, true);
    float y = 34 + wordmark(u, 30, 34, rail, true) + 30;
    u.say(40, y, t("games"), {Face::SansBold, 11, theme::faint, 1.6f, true});
    y += u.line({Face::SansBold, 11}) + 8;
    for (const Entry &e : m.entries())
        y += flat_row(u, e, 30, y, rail, true) + 6;
    // The legal line at the foot, the search (or Look again) over it.
    const Style legal{Face::Sans, 10, alpha(theme::faint, 0.8f)};
    const auto ls = u.wrap(m.config().legal.empty() ? t("defaultLegal") : m.config().legal.text(),
                           legal, rail - 10);
    const float legal_y = H - 34 - u.height(ls.size(), legal);
    u.lines(40, legal_y, rail - 10, ls, legal);
    const Style small{Face::Sans, 12, u.hovered("refresh") ? theme::dim : theme::faint};
    const float ry = legal_y - 10 - u.line(small);
    if (m.scanning()) {
        u.say(40, ry, t("searching"), small);
    } else {
        const std::string label = "↻ " + t("refresh");
        u.say(40, ry, label, small);
        u.hit(40, ry, u.width(label, small), u.line(small), "refresh", [&m] { m.refresh(); });
    }
    {
        const Style link{Face::Sans, 12, u.hovered("flatsettings") ? theme::dim : theme::faint};
        const std::string label = t("settings");
        const float lw = u.width(label, link), lx = 30 + rail - lw;
        u.say(lx, ry, label, link);
        View &v = u.v;
        u.hit(lx, ry, lw, u.line(link), "flatsettings", [&v] { v.settings_ = true; });
    }
    const Entry *e = m.selected();
    if (!e)
        return;
    const float cx = panel + 36, cw = std::min(980.0f, W - panel) - 72;
    const float card_h = std::min(H * 0.58f, std::min(980.0f, W - rail - 120) / 1.5f);
    hero_card(u, *e, cx, 34, cw, card_h);
    y = 34 + card_h + 24;
    y += flat_details(u, *e, cx, y, cw, true) + 24;
    flat_actions(u, *e, cx, y, cw, true);
}

// A narrow window: the card, its details and the legal line in a column that
// scrolls, Play at the foot.
void flat_narrow(Ui &u) {
    Model &m = u.m;
    View &v = u.v;
    const float W = u.look.width, H = u.look.height;
    const Entry *e = m.selected();
    const float bar = e ? 10 + 52 + 8 : 0;
    const float card_h = std::min({W - 36, H * 0.52f, 640.0f});
    // Measured, then drawn shifted by the scroll.
    float content = 12 + wordmark(u, 22, 0, W - 44, false) + 20 + card_h + 44;
    if (e)
        content += flat_details(u, *e, 22, 0, W - 44, false) + 20;
    const Style legal{Face::Sans, 10, alpha(theme::faint, 0.8f)};
    const auto ls = u.wrap(m.config().legal.empty() ? t("defaultLegal") : m.config().legal.text(),
                           legal, W - 44);
    content += u.height(ls.size(), legal) + 12;
    v.scroll_max_ = std::max(0.0f, content - (H - bar));
    v.scroll_ = std::clamp(v.scroll_, 0.0f, v.scroll_max_);
    u.c.set_clip(u.sp.r(0, 0, W, H - bar));
    float y = 12 - v.scroll_;
    {
        // Settings, at the wordmark's right.
        const Style link{Face::Sans, 13, u.hovered("flatsettings") ? theme::dim : theme::faint};
        const std::string label = t("settings");
        const float lw = u.width(label, link), lx = W - 22 - lw;
        u.say(lx, y + 4, label, link);
        u.hit(lx, y, lw, u.line(link) + 8, "flatsettings", [&v] { v.settings_ = true; });
    }
    y += wordmark(u, 22, y, W - 44 - 90, true) + 20;
    if (e) {
        hero_card(u, *e, 18, y, W - 36, card_h);
        // Which of the games the card shows; a tap picks one.
        const size_t n = m.entries().size();
        float dx = W / 2 - float(n) * 13;
        for (const Entry &g : m.entries()) {
            const bool on = g.spec.id == m.selected_id();
            const float d = on ? 10 : 8;
            u.c.rounded(u.sp.r(dx + 13 - d / 2, y + card_h + 16 - d / 2, d, d), int(d / 2 * u.sp.s),
                        on ? theme::gold : alpha(theme::text, 0.4f));
            const std::string id = g.spec.id;
            u.hit(dx, y + card_h + 5, 26, 22, "dot:" + id, [&m, id] { m.select(id); });
            dx += 26;
        }
        y += card_h + 44;
        y += flat_details(u, *e, 22, y, W - 44, true) + 20;
    }
    u.lines(22, y, W - 44, ls, legal);
    u.c.reset_clip();
    if (e) {
        u.c.gradient(u.sp.r(0, H - bar - 20, W, bar + 20),
                     {{0, alpha(theme::ink, 0)}, {0.5f, alpha(theme::ink, 0.9f)}});
        const float bw = std::min(560.0f, W - 36);
        const std::string label = installs(*e)       ? t("installFromGog")
                                  : e->interrupted() ? t("resumeInstall")
                                                     : t("play");
        std::function<void()> act =
            installs(*e)       ? std::function<void()>([&m] { install_start(m); })
            : e->interrupted() ? std::function<void()>([&m] { m.resume_install(); })
                               : std::function<void()>([&m] { m.play(); });
        const bool enabled = installs(*e) || e->interrupted() || e->can_play();
        gold_button(u, (W - bw) / 2, H - bar + 10 - 8, bw, label, "primary", act, enabled);
        if (enabled)
            v.default_action_ = act;
    }
}

void flat_progress(Ui &u, const Progress &p) {
    Model &m = u.m;
    const float W = u.look.width, H = u.look.height;
    u.c.fill({0, 0, u.c.width(), u.c.height()}, rgbf(0, 0, 0, 0.45f));
    const float w = std::min(460.0f, W - 48);
    const Style head{Face::SerifBold, 17, theme::text};
    const Style small{Face::Sans, 12, theme::faint};
    const Style mono{Face::Mono, 11, theme::faint};
    const float h = 22 + u.line(head) + 12 + 6 + 12 + 34 + 12 + u.line(mono) + 22;
    const float x = (W - w) / 2, y = (H - h) / 2;
    const Rect r = u.sp.r(x, y, w, h);
    u.c.shadow(r, int(40 * u.sp.s), rgbf(0, 0, 0, 0.6f));
    u.c.rounded(r, int(18 * u.sp.s), alpha(theme::ink, 0.92f));
    u.c.rounded(r, int(18 * u.sp.s), theme::stroke, 1);
    std::string headline;
    switch (p.phase) {
    case Progress::Copying:
        headline = t("importing", {{"name", p.name}});
        break;
    case Progress::Checking:
        headline = t("checking", {{"name", p.name}});
        break;
    case Progress::Extracting:
        headline = t("installing", {{"name", p.name}});
        break;
    case Progress::Verifying:
        headline = t("verifying", {{"name", p.name}});
        break;
    default:
        headline = t("patching", {{"name", p.name}});
        break;
    }
    float cy = y + 22;
    u.say(x + 22, cy, u.fit(headline, head, w - 44), head);
    cy += u.line(head) + 12;
    const Rect track = u.sp.r(x + 22, cy, w - 44, 6);
    u.c.rounded(track, track.h / 2, rgbf(1, 1, 1, 0.10f));
    u.c.rounded({track.x, track.y,
                 std::max(int(6 * u.sp.s), int(float(track.w) * float(p.fraction()))), track.h},
                track.h / 2,
                {{0, rgbf(0.98f, 0.86f, 0.58f)}, {0.5f, theme::gold}, {1, theme::gold_deep}});
    cy += 6 + 12;
    const float bw = ghost_width(u, t("cancel"));
    u.say(x + 22, cy + (34 - u.line(small)) / 2,
          u.fit(std::to_string(p.files_done) + " / " + std::to_string(p.files_total) + " · " +
                    progress_of(p.bytes_done, p.bytes_total),
                small, w - 44 - bw - 12),
          small);
    auto cancel = [&m] { m.cancel_import(); };
    ghost_button(u, x + w - 22 - bw, cy, bw, t("cancel"), "cancel", cancel);
    u.v.cancel_action_ = cancel;
    cy += 34 + 12;
    u.say(x + 22, cy, u.fit(p.current, mono, w - 44, Cut::Middle), mono);
}

// ---------------------------------------------------------------------------
// Settings
// ---------------------------------------------------------------------------

// The square settings' sections (Look::square), in their order.
enum Section { Graphics, Touch, Game, LanguageSection };

struct Row {
    std::string title;
    std::vector<std::string> choices;
    int chosen;
    std::function<void(int)> choose;
    Section section = Graphics;
};

std::vector<Row> setting_rows(Model &m) {
    // The game's pacing and look (mods/settings_file.h), read when it starts.
    // Metal's HUD, MetalFX's render quality and the Mac trackpad's camera are
    // Apple's own and are left out here; a phone or tablet gets its own rows
    // after these, as the SwiftUI launcher has them on iOS.
    std::vector<Row> rows = {
        {t("frameLimit"),
         {t("frameLimitGame"), "40", "60", "120"},
         m.frame_limit(),
         [&m](int i) { m.set_frame_limit(i); }},
        {t("energySaver"),
         {t("auto"), t("always"), t("never")},
         m.energy_saver(),
         [&m](int i) { m.set_energy_saver(i); }},
        {t("idleFrames"),
         {t("auto"), t("on"), t("off")},
         m.idle_frames(),
         [&m](int i) { m.set_idle_frames(i); }},
        {t("uiBounds"),
         {t("uiBoundsScreen"), "21:9", "16:9", "4:3"},
         m.ui_bounds(),
         [&m](int i) { m.set_ui_bounds(i); }},
        {t("startupVideos"),
         {t("showVideos"), t("skipVideos")},
         m.skip_intro() ? 1 : 0,
         [&m](int i) { m.set_skip_intro(i == 1); },
         Game},
    };
    if (m.touch()) {
        rows.push_back({t("battleCells"),
                        {t("off"), t("on")},
                        m.battle_cells() ? 1 : 0,
                        [&m](int i) { m.set_battle_cells(i == 1); },
                        Touch});
        // host.ui/phone_interface 0 never, 1 by the device, 2 always; shown
        // as auto, always, never.
        const int p = m.phone_interface();
        rows.push_back({t("phoneInterface"),
                        {t("auto"), t("always"), t("never")},
                        p == 2   ? 1
                        : p == 0 ? 2
                                 : 0,
                        [&m](int i) {
                            m.set_phone_interface(i == 1 ? 2 : i == 2 ? 0 : 1);
                        },
                        Touch});
        // The 3D's size (the rest upscaled), as the SwiftUI launcher's
        // Graphics quality has it.
        rows.push_back({t("renderQuality"),
                        {t("auto"), t("renderNative"), t("renderQualityChoice"), t("renderBalanced"),
                         t("renderPerformance")},
                        m.render_quality(),
                        [&m](int i) { m.set_render_quality(i); }});
        // The game's commands beside the camera (the control panel), and
        // native touch, as the SwiftUI launcher shows them.
        rows.push_back({t("commandPanel"),
                        {t("showVideos"), t("hideButtons")},
                        m.command_panel() ? 0 : 1,
                        [&m](int i) { m.set_command_panel(i == 0); },
                        Touch});
        rows.push_back({t("touchMode"),
                        {t("touchCursor"), t("touchNative")},
                        m.native_touch() ? 1 : 0,
                        [&m](int i) { m.set_native_touch(i == 1); },
                        Touch});
        // The game's menus drawn natively (the game's native-screens), from its next start.
        rows.push_back({t("menus"),
                        {t("menusNative"), t("menusGame")},
                        m.native_menus() ? 0 : 1,
                        [&m](int i) { m.set_native_menus(i == 0); },
                        Game});
    }
    return rows;
}

std::string language_name() {
    for (const Language &l : languages())
        if (l.code == chosen_language())
            return l.name;
    return t("languageSystem");
}

// The settings page: its natural height for `draw` false, laid out in a box
// 860 points wide.
float skin_settings(Ui &u, float H, bool draw) {
    const Skin &skin = *u.skin;
    Model &m = u.m;
    View &v = u.v;
    const float x = 70, w = 860 - 70 - 78;
    const Style label{Face::Menu, 22, skin_color::navy};
    if (draw) {
        const Rect page = u.sp.r(0, 0, 860, H);
        u.cast("page", page, 15, 18, 0.6f,
               [&](Canvas &c, Rect r) { c.image(u.white(skin[Tex::Page]), r); });
        u.picture(skin[Tex::Page], 0, 0, 860, H);
    }
    float y = 64;
    const Style title{Face::Menu, 40, skin_color::navy};
    if (draw)
        u.say(x, y, t("settings"), title);
    y += u.line(title) + 4 + 14;
    // A setting's name in its 220 points, on a second line where a
    // language's words are too long for one; its height.
    auto row_label = [&](float ry, const std::string &text) {
        const auto ls = u.wrap(text, label, 220);
        if (draw)
            u.lines(x, ry + 4, 220, ls, label);
        return u.height(ls.size(), label) + 8;
    };
    // The language: the one chosen in the options' own lettering, a menu of
    // the languages in their own names under it.
    {
        row_label(y, t("languageLabel"));
        const std::string name = language_name();
        const float lx = x + 220 + 16, nw = u.width(name, label);
        const float h = check_height(u, 22);
        if (draw) {
            const Color c =
                u.hovered("language") || v.menu_ ? skin_color::navy_hover : skin_color::navy;
            u.say(lx, y + (h - u.line(label)) / 2, name, {Face::Menu, 22, c});
            // A small triangle pointing down, for the menu's chevron.
            const float k = 22 * 0.55f;
            const Rect tri = u.sp.r(lx + nw + 8, y + h / 2 - k / 4, k, k / 2);
            for (int row = 0; row < tri.h; ++row) {
                const int inset = row * tri.w / (2 * std::max(1, tri.h));
                u.c.fill({tri.x + inset, tri.y + row, tri.w - 2 * inset, 1}, c);
            }
            u.hit(lx, y, nw + 8 + k, h, "language", [&v] { v.menu_ = !v.menu_; });
            v.menu_anchor_ = u.sp.r(lx, y + h, nw, 0);
        }
        y += h + 14;
    }
    if (draw)
        divider(u, x, y + 6, w);
    y += 14 + 14;
    const float flow_w = w - 220 - 16;
    for (const Row &r : setting_rows(m)) {
        std::vector<float> widths;
        for (const std::string &c : r.choices)
            widths.push_back(check_width(u, c, 22));
        const auto places = flow(widths, flow_w, 22);
        const int rows = places.empty() ? 1 : places.back().row + 1;
        const float ch = check_height(u, 22);
        const float lh = row_label(y, r.title);
        if (draw)
            for (size_t i = 0; i < r.choices.size(); ++i) {
                const int idx = int(i);
                const auto choose = r.choose;
                skin_check(u, x + 236 + places[i].x, y + float(places[i].row) * (ch + 4),
                           r.choices[i], r.chosen == idx, 22,
                           "set:" + r.title + ":" + std::to_string(i),
                           [choose, idx] { choose(idx); });
            }
        y += std::max(lh, float(rows) * ch + float(rows - 1) * 4) + 14;
    }
    // Animated models on the GPU (native/gpu_skin.cpp), read when the game starts.
    const float gh = row_label(y, t("gpuSkin"));
    if (draw)
        skin_check(u, x + 236, y, t("gpuSkinOn"), m.gpu_skin(), 22, "set:gpuskin",
                   [&m] { m.set_gpu_skin(!m.gpu_skin()); });
    y += std::max(gh, check_height(u, 22)) + 14;
    if (draw)
        divider(u, x, y + 6, w);
    y += 14 + 14;
    // The game folders, Add…, where installs go.
    {
        const float bw = button_width(u, Kind::Small, t("addFolder"));
        const float tw = w - bw - 14;
        float cy = y;
        if (draw)
            u.say(x, cy, t("gameFolders"), label);
        cy += u.line(label) + 4;
        const std::vector<std::string> roots = m.remembered_roots();
        const Style muted{Face::Body, 14, skin_color::ink_muted};
        const Style mono{Face::Mono, 13, rgb(0x4a3518)};
        if (roots.empty()) {
            if (draw)
                u.say(x, cy, u.fit(t("noFolders"), muted, tw), muted);
            cy += u.line(muted) + 4;
        }
        for (size_t i = 0; i < roots.size() && i < 4; ++i) {
            if (draw)
                u.say(x, cy, u.fit(location(roots[i]), mono, tw, Cut::Middle), mono);
            cy += u.line(mono) + 4;
        }
        const std::string base = Model::import_base();
        if (!base.empty()) {
            const Style small{Face::Body, 13, skin_color::ink_muted};
            auto ls = u.wrap(t("installsGoTo") + ": " + location(base), small, tw);
            if (ls.size() > 2) {
                ls.resize(2);
                ls[1] = u.fit(ls[1] + "…", small, tw);
            }
            cy += 2;
            if (draw)
                u.lines(x, cy, tw, ls, small);
            cy += u.height(ls.size(), small);
        }
        if (draw)
            skin_button(u, Kind::Small, x + w - bw, y, bw, t("addFolder"), "addfolder",
                        [&m] { m.pick_folder(); });
        y = std::max(cy, y + 38) + 14;
    }
    if (!m.profile_dir().empty()) {
        if (draw)
            divider(u, x, y + 6, w);
        y += 14 + 14;
        const float bw = button_width(u, Kind::Small, t("show"));
        const Style mono{Face::Mono, 13, rgb(0x4a3518)};
        const float bh = u.line(label) + 2 + u.line(mono);
        const float h = std::max(bh, 38.0f);
        if (draw) {
            u.say(x, y + (h - bh) / 2, t("savesFolder"), label);
            u.say(x, y + (h - bh) / 2 + u.line(label) + 2,
                  u.fit(location(m.profile_dir()), mono, w - bw - 14, Cut::Middle), mono);
            if (Model::can_reveal())
                skin_button(u, Kind::Small, x + w - bw, y + (h - 38) / 2, bw, t("show"), "showsaves",
                            [&m] { m.reveal_saves(); });
        }
        y += h + 14;
        if (Model::can_transfer_saves()) {
            // To a ZIP the player keeps, and back (another device, a backup).
            const float ew = button_width(u, Kind::Small, t("exportSaves"));
            const float iw = button_width(u, Kind::Small, t("importSaves"));
            if (draw) {
                skin_button(u, Kind::Small, x + w - ew - 14 - iw, y, ew, t("exportSaves"), "exportsaves",
                            [&m] { m.export_saves(); });
                skin_button(u, Kind::Small, x + w - iw, y, iw, t("importSaves"), "importsaves",
                            [&m] { m.import_saves(); });
            }
            y += 38 + 14;
        }
    }
    if (Model::can_share_logs()) {
        // The logs, for a report of a problem.
        if (draw)
            divider(u, x, y + 6, w);
        y += 14 + 14;
        const float bw = button_width(u, Kind::Small, t("sendLogs"));
        const Style small{Face::Body, 13, skin_color::ink_muted};
        const auto ls = u.wrap(t("logsHint"), small, w - bw - 14);
        const float bh = u.line(label) + 2 + u.height(ls.size(), small);
        const float h = std::max(bh, 38.0f);
        if (draw) {
            u.say(x, y + (h - bh) / 2, t("logsLabel"), label);
            u.lines(x, y + (h - bh) / 2 + u.line(label) + 2, w - bw - 14, ls, small);
            skin_button(u, Kind::Small, x + w - bw, y + (h - 38) / 2, bw, t("sendLogs"), "sendlogs",
                        [&m] { m.share_logs(); });
        }
        y += h + 14;
    }
    const float bw = button_width(u, Kind::Dialog, t("done"));
    const float natural = y + 50 + 60;
    if (draw) {
        auto done = [&v] { v.settings_ = false, v.menu_ = false; };
        skin_button(u, Kind::Dialog, (860 - bw) / 2, std::max(y, H - 60 - 50), bw, t("done"),
                    "done", done);
        u.v.default_action_ = done;
        u.v.cancel_action_ = done;
    }
    return natural;
}

// The settings page in the flat look (no game's textures yet, or a narrow
// window): the language, then the same rows as the parchment page, as
// choices in a row. Laid out in a box 640 points wide; its natural height
// for `draw` false.
float flat_settings(Ui &u, float H, bool draw) {
    Model &m = u.m;
    View &v = u.v;
    const float W = 640, x = 30, w = W - 60;
    if (draw) {
        const Rect r = u.sp.r(0, 0, W, H);
        u.c.shadow(r, int(30 * u.sp.s), rgbf(0, 0, 0, 0.6f));
        u.c.rounded(r, int(16 * u.sp.s), alpha(theme::ink, 0.97f));
        u.c.rounded(r, int(16 * u.sp.s), theme::stroke, 1);
        u.hit(0, 0, W, H, "settingspanel", nullptr);
    }
    float y = 28;
    const Style title{Face::SerifBold, 24, theme::text};
    if (draw)
        u.say(x, y, t("settings"), title);
    y += u.line(title) + 16;
    const Style label{Face::Sans, 13, theme::dim};
    // A row: its name over its choices, the chosen one ringed in gold.
    auto row = [&](const std::string &name, const std::vector<std::string> &choices, int chosen,
                   const std::string &key, const std::function<void(int)> &choose) {
        if (draw)
            u.say(x, y, name, label);
        y += u.line(label) + 8;
        std::vector<float> widths;
        for (const std::string &c : choices)
            widths.push_back(ghost_width(u, c) + 8);
        const auto places = flow(widths, w, 8);
        int rows = 1;
        for (size_t i = 0; i < choices.size(); ++i) {
            rows = std::max(rows, places[i].row + 1);
            if (!draw)
                continue;
            const float bx = x + places[i].x, by = y + float(places[i].row) * 42;
            const int idx = int(i);
            ghost_button(u, bx, by, widths[i] - 8, choices[i], key + ":" + std::to_string(i),
                         [choose, idx] { choose(idx); });
            if (idx == chosen)
                u.c.rounded(u.sp.r(bx, by, widths[i] - 8, 34), int(17 * u.sp.s), theme::gold, 2);
        }
        y += float(rows) * 42 + 10;
    };
    {
        std::vector<std::string> names = {t("languageSystem")};
        std::vector<std::string> codes = {""};
        int chosen = 0;
        for (const Language &l : languages()) {
            if (l.code == chosen_language())
                chosen = int(codes.size());
            names.push_back(l.name);
            codes.push_back(l.code);
        }
        row(t("languageLabel"), names, chosen, "lang", [&m, codes](int i) { m.set_language(codes[size_t(i)]); });
    }
    for (const Row &r : setting_rows(m))
        row(r.title, r.choices, r.chosen, "set:" + r.title, r.choose);
    row(t("gpuSkin"), {t("on"), t("off")}, m.gpu_skin() ? 0 : 1, "set:gpuskin",
        [&m](int i) { m.set_gpu_skin(i == 0); });
    if (Model::can_transfer_saves()) {
        if (draw)
            u.say(x, y, t("savesFolder"), label);
        y += u.line(label) + 8;
        if (draw) {
            const float ew = ghost_width(u, t("exportSaves"));
            ghost_button(u, x, y, ew, t("exportSaves"), "exportsaves", [&m] { m.export_saves(); });
            ghost_button(u, x + ew + 8, y, ghost_width(u, t("importSaves")), t("importSaves"), "importsaves",
                         [&m] { m.import_saves(); });
        }
        y += 42 + 10;
    }
    if (Model::can_share_logs()) {
        if (draw)
            u.say(x, y, t("logsLabel"), label);
        y += u.line(label) + 8;
        if (draw)
            ghost_button(u, x, y, ghost_width(u, t("sendLogs")), t("sendLogs"), "sendlogs",
                         [&m] { m.share_logs(); });
        y += 42 + 10;
    }
    y += 6;
    const float bw = std::max(110.0f, ghost_width(u, t("done")));
    if (draw) {
        auto done = [&v] { v.settings_ = false, v.menu_ = false; };
        ghost_button(u, W - 30 - bw, y, bw, t("done"), "done", done);
        v.default_action_ = done;
        v.cancel_action_ = done;
    }
    return y + 34 + 28;
}

// The languages' menu under the language's name.
void language_menu(Ui &u) {
    View &v = u.v;
    Model &m = u.m;
    const float s = u.density;
    const Style st{Face::Sans, 15, skin_color::cream};
    std::vector<std::pair<std::string, std::string>> items = {{"", t("languageSystem")}, {"-", ""}};
    for (const Language &l : languages())
        items.push_back({l.code, l.name});
    float w = 0;
    for (const auto &i : items)
        w = std::max(w, text_width(i.second, {st.face, st.size * s}) / s);
    w += 24 + 28;
    const float item_h = 26, divider_h = 9;
    float h = 12;
    for (const auto &i : items)
        h += i.first == "-" ? divider_h : item_h;
    Space menu{float(v.menu_anchor_.x), float(v.menu_anchor_.y) + 4 * s, s};
    // Kept on the screen.
    menu.ox = std::min(menu.ox, float(u.c.width()) - (w + 8) * s);
    if (menu.oy + h * s > float(u.c.height()) - 8 * s)
        menu.oy = std::max(8 * s, float(u.c.height()) - (h + 8) * s);
    Ui mu{v, u.c, m, u.density, menu, u.look, u.skin};
    // A click anywhere else closes it.
    mu.hit({0, 0, u.c.width(), u.c.height()}, "menu:outside", [&v] { v.menu_ = false; });
    const Rect box = menu.r(0, 0, w, h);
    u.c.shadow({box.x, box.y + int(6 * s), box.w, box.h}, int(14 * s), rgbf(0, 0, 0, 0.5f));
    u.c.rounded(box, int(8 * s), rgbf(0.13f, 0.09f, 0.06f, 0.97f));
    u.c.rounded(box, int(8 * s), alpha(skin_color::gold, 0.45f), 1);
    float y = 6;
    for (const auto &i : items) {
        if (i.first == "-") {
            u.c.fill(menu.r(10, y + 4, w - 20, 1), alpha(skin_color::cream, 0.2f));
            y += divider_h;
            continue;
        }
        const std::string key = "lang:" + i.first;
        if (mu.hovered(key))
            u.c.rounded(menu.r(4, y, w - 8, item_h), int(5 * s), alpha(skin_color::gold, 0.3f));
        if (i.first == chosen_language())
            mu.say(10, y + (item_h - mu.line(st)) / 2, "✓", st);
        mu.say(30, y + (item_h - mu.line(st)) / 2, i.second, st);
        const std::string code = i.first;
        mu.hit(0, y, w, item_h, key, [&v, &m, code] {
            m.set_language(code);
            v.menu_ = false;
        });
        y += item_h;
    }
    v.cancel_action_ = [&v] { v.menu_ = false; };
}

// The model's notice as an alert with OK.
void alert(Ui &u, const std::string &text) {
    Model &m = u.m;
    const bool skinned = u.skin != nullptr;
    const float W = u.look.width, H = u.look.height;
    u.c.fill({0, 0, u.c.width(), u.c.height()},
             skinned ? rgbf(0.063f, 0.031f, 0.012f, 0.62f) : rgbf(0, 0, 0, 0.45f));
    // A square window's dialog: as wide as the window lets it (Look::square).
    const bool square = u.look.square;
    const float w = square ? std::min(640.0f, W - 32) : std::min(560.0f, W - 48);
    const Style st = skinned ? Style{Face::Body, 16, skin_color::ink, 0, false, 3}
                             : Style{Face::Sans, square ? 15.0f : 14.0f, theme::text, 0, false, 3};
    const auto ls = u.wrap(text, st, w - 72);
    const float bh = square ? 48 : skinned ? 50 : 34;
    const float h = std::min(H - 32, 36 + u.height(ls.size(), st) + 24 + bh + 32);
    const float x = (W - w) / 2, y = (H - h) / 2;
    const Rect r = u.sp.r(x, y, w, h);
    auto ok = [&m] { m.clear_notice(); };
    if (skinned) {
        u.cast("alert", r, 14, 10, 0.5f, [&](Canvas &c, Rect b) {
            c.nine_slice(u.white((*u.skin)[Tex::Parchment]), b, 22, 22, 22, 22, u.sp.s);
        });
        u.nine((*u.skin)[Tex::Parchment], x, y, w, h, 22, 22, 22, 22);
    } else {
        u.c.shadow(r, int(30 * u.sp.s), rgbf(0, 0, 0, 0.6f));
        u.c.rounded(r, int(14 * u.sp.s), alpha(theme::ink, 0.96f));
        u.c.rounded(r, int(14 * u.sp.s), theme::stroke, 1);
    }
    u.c.set_clip(r);
    u.lines(x + 36, y + 36, w - 72, ls, st);
    u.c.reset_clip();
    const std::string label = t("ok");
    if (skinned) {
        const float bw = std::max(square ? 150.0f : 0.0f, button_width(u, Kind::Dialog, label));
        skin_button(u, Kind::Dialog, x + (w - bw) / 2, y + h - 32 - bh, bw, label, "ok", ok, true,
                    bh);
    } else {
        const float bw = std::max(square ? 150.0f : 90.0f, ghost_width(u, label));
        ghost_button(u, x + (w - bw) / 2, y + h - 32 - bh, bw, label, "ok", ok, bh,
                     square ? 15.0f : 13.0f);
    }
    u.v.default_action_ = ok;
    u.v.cancel_action_ = ok;
}

// GOG.com's panel (Model::show_gog): sign in, the account's games, the
// language of their files, Download; installer files instead. Laid out in a
// box 620 points wide; its natural height for `draw` false.
float gog_panel(Ui &u, float H, bool draw) {
    Model &m = u.m;
    const float W = 620, x = 30, w = W - 60;
    const Color orange = rgbf(0.98f, 0.66f, 0.30f);
    if (draw) {
        const Rect r = u.sp.r(0, 0, W, H);
        u.c.shadow(r, int(30 * u.sp.s), rgbf(0, 0, 0, 0.6f));
        u.c.rounded(r, int(16 * u.sp.s), alpha(theme::ink, 0.97f));
        u.c.rounded(r, int(16 * u.sp.s), theme::stroke, 1);
        u.hit(0, 0, W, H, "gogpanel", nullptr);
    }
    float y = 28;
    const Style title{Face::SerifBold, 24, theme::text};
    if (draw)
        u.say(x, y, t("gogTitle"), title);
    y += u.line(title) + 10;
    const Style body{Face::Sans, 14, theme::dim, 0, false, 3};
    auto paragraph = [&](const std::string &text, const Style &st) {
        const auto ls = u.wrap(text, st, w);
        if (draw)
            u.lines(x, y, w, ls, st);
        y += u.height(ls.size(), st);
    };
    paragraph(t("gogIntro"), body);
    y += 18;
    const auto &account = m.gog_account();
    // The account: Sign in, or who is signed in and Sign out.
    if (!account) {
        const std::string label = m.gog_busy() ? t("gogSigningIn") : t("gogSignIn");
        const float bw = gold_width(u, label);
        if (draw) {
            gold_button(u, x, y, bw, label, "gog:signin", [&m] { m.gog_sign_in(); }, !m.gog_busy());
            if (!m.gog_busy())
                u.v.default_action_ = [&m] { m.gog_sign_in(); };
        }
        y += 52 + 18;
    } else {
        const std::string who = account->empty() ? t("gogSignedIn") : t("gogSignedInAs", {{"name", *account}});
        const float sw = ghost_width(u, t("gogSignOut"));
        const Style st{Face::Sans, 15, theme::text};
        if (draw) {
            u.say(x, y + (34 - u.line(st)) / 2, u.fit(who, st, w - sw - 16), st);
            ghost_button(u, x + w - sw, y, sw, t("gogSignOut"), "gog:signout", [&m] { m.gog_sign_out(); });
        }
        y += 34 + 18;
        // The language of the game's files, of those with manifests.
        const Style label{Face::Sans, 13, theme::dim};
        if (draw)
            u.say(x, y, t("gogGameLanguage"), label);
        y += u.line(label) + 8;
        std::vector<std::string> codes = m.gog_languages(), names;
        std::vector<float> widths;
        for (const std::string &c : codes) {
            std::string name = c;
            for (const Language &l : languages())
                if (l.code == c)
                    name = l.name;
            names.push_back(name);
            widths.push_back(ghost_width(u, name) + 8);
        }
        const auto places = flow(widths, w, 8);
        int rows = 0;
        for (size_t i = 0; i < codes.size(); ++i) {
            rows = std::max(rows, places[i].row + 1);
            if (!draw)
                continue;
            const float bx = x + places[i].x, by = y + float(places[i].row) * 42;
            const std::string code = codes[i];
            ghost_button(u, bx, by, widths[i] - 8, names[i], "gog:lang:" + code,
                         [&m, code] { m.set_gog_language(code); });
            if (code == m.gog_language())
                u.c.rounded(u.sp.r(bx, by, widths[i] - 8, 34), int(17 * u.sp.s), theme::gold, 2);
        }
        y += float(std::max(rows, 1)) * 42 + 10;
        // Each installer: in the library or not, about how big, Download.
        const auto &owned = m.gog_owned();
        for (const InstallerSpec &i : m.config().installers) {
            const std::string name = i.title.text().empty() ? i.folder : i.title.text();
            const Style ns{Face::SerifBold, 17, theme::text};
            const bool has = owned && owned->count(i.gog_id);
            std::string state = !owned ? (m.gog_busy() ? t("gogChecking") : "")
                                : has  ? t("gogOwned")
                                       : t("gogNotOwned");
            if (const int64_t size = m.gog_size(i.id); size > 0)
                state += (state.empty() ? "" : " · ") + t("gogDownloadSize", {{"size", bytes(size)}});
            const float dw = ghost_width(u, t("gogDownload")) + 16;
            const Style ss{Face::Sans, 13, has ? theme::gold : theme::dim};
            if (draw) {
                u.say(x, y, u.fit(name, ns, w - dw - 16), ns);
                u.say(x, y + u.line(ns) + 2, u.fit(state, ss, w - dw - 16), ss);
                if (has) {
                    const std::string id = i.id;
                    ghost_button(u, x + w - dw, y + 4, dw, t("gogDownload"), "gog:get:" + id, [&m, id] {
                        for (const InstallerSpec &s : m.config().installers)
                            if (s.id == id)
                                m.download_from_gog(s);
                    });
                }
            }
            y += std::max(42.0f, u.line(ns) + 2 + u.line(ss)) + 12;
        }
    }
    if (!m.gog_error().empty()) {
        paragraph(m.gog_error(), {Face::Sans, 14, orange, 0, false, 3});
        y += 14;
    }
    // Installer files instead, and Cancel.
    y += 6;
    const float iw = ghost_width(u, t("gogUseInstallers")), cw = std::max(90.0f, ghost_width(u, t("cancel")));
    if (draw) {
        auto close = [&m] { m.hide_gog(); };
        ghost_button(u, x, y, iw, t("gogUseInstallers"), "gog:files", [&m] {
            m.hide_gog();
            m.pick_installer();
        });
        ghost_button(u, x + w - cw, y, cw, t("cancel"), "gog:cancel", close);
        u.v.cancel_action_ = close;
    }
    return y + 34 + 28;
}

// ---------------------------------------------------------------------------
// A window about as wide as tall (Look::square)
// ---------------------------------------------------------------------------
// The games as cards over the selected one's panel, and the dialogs nearly
// as big as the window, at the window's own points: a foldable's inner
// screen, where the layouts above came out a strip of small print. Either
// look's own pieces (the game's parchment and buttons, or the flat panels),
// at the sizes a finger needs: 48 points and up, the main buttons 56.

using namespace square;

// What the square screens put on a panel, per look.
struct SqInk {
    Color title, text, muted, accent;
};

SqInk sq_ink(const Ui &u) {
    if (u.skin)
        return {skin_color::navy, skin_color::ink, skin_color::ink_muted, skin_color::brown};
    return {theme::text, theme::dim, theme::faint, theme::gold};
}

Style sq_heading(const Ui &u, float size) {
    return u.skin ? Style{Face::Menu, size, skin_color::navy}
                  : Style{Face::SerifBold, size * 0.86f, theme::text};
}

Style sq_label(const Ui &u, float size = 15) {
    return u.skin ? Style{Face::Label, size, skin_color::ink}
                  : Style{Face::SansBold, size, theme::text};
}

Style sq_body(const Ui &u, float size = 15, bool muted = false) {
    const SqInk ink = sq_ink(u);
    return u.skin ? Style{Face::Body, size, muted ? ink.muted : ink.text, 0, false, 2}
                  : Style{Face::Sans, size, muted ? ink.muted : ink.text, 0, false, 2};
}

// Small capitals over a list: on a panel, or (`backdrop`) on the screen's own.
Style sq_caption(const Ui &u, bool backdrop) {
    if (u.skin)
        return {Face::Label,
                13,
                backdrop ? skin_color::legal : skin_color::brown,
                1.5f,
                true,
                0,
                backdrop ? std::optional<Color>(rgbf(0, 0, 0)) : std::nullopt};
    return {Face::SansBold, 12, theme::faint, 1.5f, true};
}

float sq_pad(const Ui &u) {
    return u.skin ? 22 : 18;
}

// The look's panel: the game's parchment, or the flat look's dark glass
// (a dialog's nearly opaque, as the flat look's dialogs).
void sq_panel(Ui &u, const char *key, float x, float y, float w, float h, bool dialog = false) {
    const Rect r = u.sp.r(x, y, w, h);
    if (u.skin) {
        u.cast(key, r, 14, 10, 0.5f, [&](Canvas &c, Rect b) {
            c.nine_slice(u.white((*u.skin)[Tex::Parchment]), b, 22, 22, 22, 22, u.sp.s);
        });
        u.nine((*u.skin)[Tex::Parchment], x, y, w, h, 22, 22, 22, 22);
    } else {
        u.c.shadow({r.x, r.y + int(10 * u.sp.s), r.w, r.h}, int(24 * u.sp.s), rgbf(0, 0, 0, 0.45f));
        u.c.rounded(r, int(16 * u.sp.s), alpha(theme::ink, dialog ? 0.97f : 0.86f));
        u.c.rounded(r, int(16 * u.sp.s), theme::stroke, 1);
    }
}

// The main button (56 points) and the others (48), in the look's own.
void sq_main_button(Ui &u, float x, float y, float w, const std::string &label,
                    const std::string &key, std::function<void()> action, bool enabled = true) {
    if (u.skin)
        skin_button(u, Kind::Large, x, y, w, label, key, std::move(action), enabled, kMain, 20);
    else
        gold_button(u, x, y, w, label, key, std::move(action), enabled, kMain);
}

void sq_button(Ui &u, float x, float y, float w, const std::string &label, const std::string &key,
               std::function<void()> action, bool enabled = true) {
    // Its words a little smaller (to 13) before they are cut.
    const Style st = u.skin ? Style{Face::Label, 15} : Style{Face::Sans, 15};
    const float size = u.shrink(label, st, w - (u.skin ? 40 : 20), 13.0f / 15).size;
    if (u.skin)
        skin_button(u, Kind::Small, x, y, w, label, key, std::move(action), enabled, kTouch, size);
    else
        ghost_button(u, x, y, w, label, key, enabled ? std::move(action) : nullptr, kTouch, size);
}

float sq_button_width(const Ui &u, const std::string &label) {
    return u.skin ? u.width(label, {Face::Label, 15}) + 40 : u.width(label, {Face::Sans, 15}) + 36;
}

// A line `width` points thick, its ends round, smoothed: the icons' strokes.
void sq_stroke(Ui &u, float x0, float y0, float x1, float y1, float width, Color color) {
    const float ax = u.sp.x(x0), ay = u.sp.y(y0), bx = u.sp.x(x1), by = u.sp.y(y1);
    const float r = width * u.sp.s / 2;
    const int l = int(std::floor(std::min(ax, bx) - r - 1)),
              t = int(std::floor(std::min(ay, by) - r - 1));
    const int w = int(std::ceil(std::max(ax, bx) + r + 1)) - l,
              h = int(std::ceil(std::max(ay, by) + r + 1)) - t;
    if (w <= 0 || h <= 0)
        return;
    std::vector<uint8_t> a(size_t(w) * size_t(h));
    const float dx = bx - ax, dy = by - ay, len2 = dx * dx + dy * dy;
    for (int py = 0; py < h; ++py)
        for (int px = 0; px < w; ++px) {
            const float cx = float(l + px) + 0.5f, cy = float(t + py) + 0.5f;
            const float k =
                len2 > 0 ? std::clamp(((cx - ax) * dx + (cy - ay) * dy) / len2, 0.0f, 1.0f) : 0;
            const float d = std::hypot(cx - (ax + k * dx), cy - (ay + k * dy));
            a[size_t(py) * size_t(w) + size_t(px)] =
                uint8_t(std::lround(std::clamp(r + 0.5f - d, 0.0f, 1.0f) * 255));
        }
    u.c.coverage(l, t, w, h, a.data(), w, color);
}

// The icons, drawn on a 24-point grid scaled to `size`.
enum class Glyph { Gear, Download, Close, Check };

void sq_glyph(Ui &u, Glyph g, float x, float y, float size, Color c) {
    const float k = size / 24, wd = 2 * k;
    auto line = [&](float x0, float y0, float x1, float y1) {
        sq_stroke(u, x + x0 * k, y + y0 * k, x + x1 * k, y + y1 * k, wd, c);
    };
    switch (g) {
    case Glyph::Gear: {
        const float pi = 3.14159265f;
        for (int i = 0; i < 24; ++i) {
            const float a0 = float(i) * 2 * pi / 24, a1 = float(i + 1) * 2 * pi / 24;
            line(12 + 6 * std::cos(a0), 12 + 6 * std::sin(a0), 12 + 6 * std::cos(a1),
                 12 + 6 * std::sin(a1));
        }
        for (int i = 0; i < 8; ++i) {
            const float a = float(i) * pi / 4 + pi / 8;
            sq_stroke(u, x + (12 + 7 * std::cos(a)) * k, y + (12 + 7 * std::sin(a)) * k,
                      x + (12 + 9.6f * std::cos(a)) * k, y + (12 + 9.6f * std::sin(a)) * k,
                      3.4f * k, c);
        }
        break;
    }
    case Glyph::Download:
        line(12, 3, 12, 15);
        line(7, 10, 12, 15);
        line(17, 10, 12, 15);
        line(4, 20, 20, 20);
        break;
    case Glyph::Close:
        line(6, 6, 18, 18);
        line(18, 6, 6, 18);
        break;
    case Glyph::Check:
        line(5, 12.5f, 10, 17);
        line(10, 17, 19, 7);
        break;
    }
}

// A square button with an icon: the game's small button, or a flat ring.
void sq_icon_button(Ui &u, float x, float y, Glyph g, const std::string &key,
                    std::function<void()> action, bool on_panel) {
    Color c;
    if (u.skin) {
        skin_button(u, Kind::Small, x, y, kTouch, "", key, std::move(action), true, kTouch);
        c = u.hovered(key) ? skin_color::gold_hover : skin_color::gold;
    } else {
        const bool down = u.pressed(key);
        const Rect r = u.sp.r(x, y, kTouch, kTouch);
        u.c.rounded(r, r.h / 2,
                    rgbf(1, 1, 1,
                         down             ? 0.16f
                         : u.hovered(key) ? 0.12f
                         : on_panel       ? 0.07f
                                          : 0.09f));
        u.c.rounded(r, r.h / 2, theme::stroke, 1);
        u.hit(x, y, kTouch, kTouch, key, std::move(action));
        c = alpha(theme::text, 0.9f);
    }
    sq_glyph(u, g, x + 12, y + 12, 24, c);
}

// A choice that is on or off: a segment, a settings section, a language.
// The chosen one gold, the others dark, as the options' fields.
void sq_choice_face(Ui &u, Rect r, bool on, bool hover, int radius) {
    if (on) {
        u.c.rounded(r, radius, {{0, rgb(0xf3d27e)}, {0.55f, rgb(0xd6a446)}, {1, rgb(0xa8762a)}});
        u.c.rounded(r, radius, alpha(rgb(0xfff1c4), 0.7f), 1);
    } else if (u.skin) {
        u.c.rounded(r, radius, rgbf(0.10f, 0.08f, 0.06f, hover ? 0.70f : 0.80f));
        u.c.rounded(r, radius, alpha(skin_color::brown, 0.9f), 1);
    } else {
        u.c.rounded(r, radius, rgbf(1, 1, 1, hover ? 0.11f : 0.06f));
        u.c.rounded(r, radius, theme::stroke, 1);
    }
}

Style sq_choice_text(const Ui &u, bool on, float size) {
    const Color text = on ? rgb(0x2a1a0c) : u.skin ? skin_color::cream : theme::text;
    return {on ? Face::SansBold : Face::Sans, size, text};
}

// A button that is a choice, its words at the leading edge (a section, a language).
void sq_option(Ui &u, float x, float y, float w, float h, const std::string &label, bool on,
               const std::string &key, std::function<void()> action, float size = 15) {
    sq_choice_face(u, u.sp.r(x, y, w, h), on, u.hovered(key), int(6 * u.sp.s));
    const Style st = sq_choice_text(u, on, size);
    u.say(x + 12, y + (h - u.line(st)) / 2, u.fit(label, st, w - 24), st);
    u.hit(x, y, w, h, key, std::move(action));
}

// A row's choices as one segmented control 44 points tall; in two rows where
// their words do not fit one. Its height.
float sq_segments(Ui &u, float x, float y, float w, const std::vector<std::string> &choices,
                  int chosen, const std::string &key, const std::function<void(int)> &choose,
                  bool draw) {
    const int n = int(choices.size());
    if (n == 0)
        return 0;
    // The words at 14, down to 12, in the chosen one's bold, must fit: each
    // segment as wide as its words need, what is left shared out evenly.
    auto need = [&](int from, int to, float size) {
        float sum = 0;
        for (int i = from; i < to; ++i)
            sum += u.width(choices[size_t(i)], sq_choice_text(u, true, size)) + 16;
        return sum;
    };
    auto fits = [&](int per_row, float size) {
        for (int from = 0; from < n; from += per_row)
            if (need(from, std::min(n, from + per_row), size) > w)
                return false;
        return true;
    };
    int rows = 1;
    float size = 14;
    while (size > 12 && !fits(n, size))
        size -= 0.5f;
    if (!fits(n, size)) {
        rows = 2;
        size = 14;
        while (size > 12 && !fits((n + 1) / 2, size))
            size -= 0.5f;
    }
    const float h = float(rows) * kSegment;
    if (!draw)
        return h;
    const int per_row = (n + rows - 1) / rows;
    const Rect box = u.sp.r(x, y, w, h);
    const int radius = int(7 * u.sp.s);
    sq_choice_face(u, box, false, false, radius);
    float sx = x;
    for (int i = 0; i < n; ++i) {
        const int row = i / per_row, col = i % per_row;
        const int from = row * per_row, to = std::min(n, from + per_row);
        if (col == 0)
            sx = x;
        const float spare = std::max(0.0f, w - need(from, to, size)) / float(to - from);
        const float sw = u.width(choices[size_t(i)], sq_choice_text(u, true, size)) + 16 + spare;
        const float sy = y + float(row) * kSegment;
        const std::string k = key + ":" + std::to_string(i);
        const bool on = i == chosen;
        if (on) {
            sq_choice_face(u, u.sp.r(sx + 3, sy + 3, sw - 6, kSegment - 6), true, false,
                           int(5 * u.sp.s));
        } else {
            if (u.hovered(k))
                u.c.rounded(u.sp.r(sx + 3, sy + 3, sw - 6, kSegment - 6), int(5 * u.sp.s),
                            rgbf(1, 1, 1, 0.08f));
            if (col > 0 && i - 1 != chosen)
                u.c.fill(u.sp.r(sx, sy + 10, 1 / u.sp.s, kSegment - 20),
                         u.skin ? alpha(skin_color::brown, 0.9f) : theme::stroke);
        }
        if (row > 0 && col == 0)
            u.c.fill(u.sp.r(x + 8, sy, w - 16, 1 / u.sp.s),
                     u.skin ? alpha(skin_color::brown, 0.9f) : theme::stroke);
        const Style st = sq_choice_text(u, on, size);
        u.say(sx, sy + (kSegment - u.line(st)) / 2, u.fit(choices[size_t(i)], st, sw - 8), st, sw,
              0.5f);
        const int idx = i;
        const auto pick = choose;
        u.hit(sx, sy, sw, kSegment, k, [pick, idx] { pick(idx); });
        sx += sw;
    }
    return h;
}

// The look's own heading at the top of a dialog, a close button beside it.
void sq_dialog_head(Ui &u, float x, float y, float w, const std::string &title,
                    std::function<void()> close) {
    const Style st = u.shrink(title, sq_heading(u, 27), w - kTouch - 12, 0.7f);
    u.say(x, y + (kTouch - u.line(st)) / 2, u.fit(title, st, w - kTouch - 12), st);
    sq_icon_button(u, x + w - kTouch, y, Glyph::Close, "close", std::move(close), true);
}

// The words of a game's state for its card: the parchment's or the flat look's.
std::pair<std::string, Color> sq_status(const Ui &u, const Entry &e) {
    if (u.skin)
        return skin_status(e);
    const StatusInfo info = status_info(e);
    return {info.label, info.color};
}

// A game's card: its splash, its title, its state; a tap selects it.
void sq_card(Ui &u, const Entry &e, float x, float y, float w, float h) {
    Model &m = u.m;
    const bool selected = e.spec.id == m.selected_id();
    const std::string key = "game:" + e.spec.id;
    const Rect box = u.sp.r(x, y, w, h);
    const float p = u.skin ? 12 : 10;
    if (u.skin) {
        u.cast("card", box, 10, 6, 0.45f, [&](Canvas &c, Rect b) {
            c.nine_slice(u.white((*u.skin)[Tex::Parchment]), b, 22, 22, 22, 22, u.sp.s);
        });
        u.nine((*u.skin)[Tex::Parchment], x, y, w, h, 22, 22, 22, 22);
        if (selected) {
            u.nine((*u.skin)[Tex::RowSelected], x + 6, y + 6, w - 12, h - 12, 4, 4, 4, 4, 110,
                   Blend::Add);
            u.c.rounded(u.sp.r(x - 3, y - 3, w + 6, h + 6), int(8 * u.sp.s), skin_color::gold,
                        std::max(2, int(std::lround(2.5f * u.sp.s))));
        } else if (u.hovered(key))
            u.nine((*u.skin)[Tex::RowHover], x + 6, y + 6, w - 12, h - 12, 4, 4, 4, 4, 255,
                   Blend::Add);
    } else {
        u.c.rounded(box, int(14 * u.sp.s),
                    selected         ? rgbf(1, 1, 1, 0.10f)
                    : u.hovered(key) ? rgbf(1, 1, 1, 0.07f)
                                     : alpha(theme::ink, 0.78f));
        u.c.rounded(box, int(14 * u.sp.s),
                    selected ? alpha(theme::accent(e.spec.accent), 0.85f) : theme::stroke,
                    std::max(1, int(std::lround((selected ? 1.5f : 0.6f) * u.sp.s))));
    }
    // The splash: the top part of the card.
    const float art_h = std::max(48.0f, h * 0.46f);
    const float ax = x + p, ay = y + p, aw = w - 2 * p, ah = art_h - p;
    if (u.skin) {
        const Rect r = u.sp.r(ax, ay, aw, ah);
        u.c.fill(r, rgb(0x120a05));
        if (e.art)
            u.cover(*e.art, u.sp.r(ax + 4, ay + 4, aw - 8, ah - 8), 0,
                    e.state.kind == GameState::NotFound ? 150 : 255);
        else
            placeholder(u.c, u.sp.r(ax + 4, ay + 4, aw - 8, ah - 8), theme::accent(e.spec.accent));
        u.nine((*u.skin)[Tex::DarkBox], ax, ay, aw, ah, 6, 6, 6, 6, 255, Blend::Over, false);
    } else {
        const Rect r = u.sp.r(ax, ay, aw, ah);
        u.c.image(rounded_picture(u, e, r, 9, false), r,
                  e.state.kind == GameState::NotFound ? 150 : 255);
    }
    // The title in up to two lines (a size smaller where it needs three),
    // the state at the foot.
    const auto status = sq_status(u, e);
    const Style sst{u.skin ? Face::Label : Face::Sans, 13, status.second};
    const float foot = y + h - p - u.line(sst);
    const float tw = w - 2 * p;
    Style title =
        u.skin ? Style{Face::Menu, 19, skin_color::navy} : Style{Face::SerifBold, 16, theme::text};
    std::vector<std::string> tl = u.wrap(e.spec.title.text(), title, tw);
    const float room = foot - 4 - (y + art_h + 6);
    while (title.size > 13 && (tl.size() > 2 || u.height(tl.size(), title) > room)) {
        title.size -= 1;
        tl = u.wrap(e.spec.title.text(), title, tw);
    }
    while (!tl.empty() && u.height(tl.size(), title) > room)
        tl.pop_back();
    if (tl.size() < u.wrap(e.spec.title.text(), title, tw).size() && !tl.empty())
        tl.back() = u.fit(tl.back() + "…", title, tw);
    u.lines(x + p, y + art_h + 6, tw, tl, title);
    const Rect dot = u.sp.r(x + p, foot + (u.line(sst) - 8) / 2, 8, 8);
    u.c.rounded(dot, dot.h / 2, status.second);
    u.say(x + p + 14, foot, u.fit(status.first, sst, tw - 14), sst);
    const std::string id = e.spec.id;
    u.hit(x, y, w, h, key, [&m, id] { m.select(id); });
}

// The selected game's panel: its title and version, where it is (or what to
// do), its blurb where there is room, Play and the folder buttons at its foot.
void sq_details(Ui &u, const Entry &e, float x, float y, float w, float h) {
    Model &m = u.m;
    sq_panel(u, "details", x, y, w, h);
    const float p = sq_pad(u), ix = x + p, iw = w - 2 * p;
    const SqInk ink = sq_ink(u);
    // The buttons first: what is left above them holds the words.
    std::string primary;
    std::function<void()> act;
    bool enabled = true;
    if (installs(e)) {
        primary = t("installFromGog");
        act = [&m] { install_start(m); };
    } else if (e.interrupted()) {
        primary = t("resumeInstall");
        act = [&m] { m.resume_install(); };
    } else {
        primary = e.playable_here ? t("play") : t("portInTheWorks");
        act = [&m] { m.play(); };
        enabled = e.can_play();
    }
    struct Secondary {
        std::string label, key;
        std::function<void()> action;
    };
    std::vector<Secondary> more = {{t("chooseFolder"), "folder", [&m] { m.pick_folder(); }}};
    if (!m.profile_dir().empty() && Model::can_reveal())
        more.push_back({t("saves"), "saves", [&m] { m.reveal_saves(); }});
    // Play half as wide again as each of the others.
    const float by = y + h - p - kMain;
    const float unit = (iw - 10 * float(more.size())) / (1.5f + float(more.size()));
    sq_main_button(u, ix, by, 1.5f * unit, primary, "primary", act, enabled);
    if (enabled)
        u.v.default_action_ = act;
    float bx = ix + 1.5f * unit + 10;
    for (const Secondary &s : more) {
        sq_button(u, bx, by + (kMain - kTouch) / 2, unit, s.label, s.key, s.action);
        bx += unit + 10;
    }
    // The words, top down, as far as they fit.
    const float bottom = by - 8;
    float cy = y + p - (u.skin ? 4 : 0);
    std::string meta;
    if (!e.spec.version.empty())
        meta = t("version") + " " + e.spec.version;
    const Style ms{u.skin ? Face::Label : Face::Sans, 13, ink.muted};
    const float mw = meta.empty() ? 0 : u.width(meta, ms) + 12;
    const Style title = u.shrink(e.spec.title.text(), sq_heading(u, 25), iw - mw, 0.72f);
    u.say(ix, cy, u.fit(e.spec.title.text(), title, iw - mw), title);
    if (!meta.empty())
        u.say(ix, cy + ascent(u.font(title)) / u.sp.s - ascent(u.font(ms)) / u.sp.s, meta, ms, iw,
              1);
    cy += u.line(title) + 2;
    auto paragraph = [&](const std::string &text, const Style &st, bool cut_middle) {
        if (text.empty() || cy + u.line(st) > bottom)
            return;
        std::vector<std::string> ls =
            cut_middle ? std::vector<std::string>{u.fit(text, st, iw, Cut::Middle)}
                       : u.wrap(text, st, iw);
        size_t fit = 0;
        while (fit < ls.size() && cy + u.height(fit + 1, st) <= bottom)
            ++fit;
        if (fit < ls.size()) {
            ls.resize(fit);
            if (!ls.empty())
                ls.back() = u.fit(ls.back() + "…", st, iw);
        }
        u.lines(ix, cy, iw, ls, st);
        cy += u.height(ls.size(), st) + 6;
    };
    const StatusInfo info = status_info(e);
    if (e.can_play()) {
        paragraph(info.detail, Style{Face::Mono, 12.5f, ink.muted}, true);
        // The blurb only whole.
        const Style bs = sq_body(u, 15);
        const auto ls = u.wrap(e.spec.blurb.text(), bs, iw);
        if (!ls.empty() && cy + u.height(ls.size(), bs) <= bottom)
            paragraph(e.spec.blurb.text(), bs, false);
    } else {
        paragraph(info.detail, sq_body(u, 14, true), false);
    }
}

// The legal line under everything; its height.
float sq_legal(Ui &u, float x, float y, float w, bool draw) {
    const Style st = u.skin ? Style{Face::Label, 12, skin_color::legal, 0, false, 1, rgbf(0, 0, 0)}
                            : Style{Face::Sans, 12, alpha(theme::faint, 0.9f), 0, false, 1};
    std::string text = u.m.config().legal.empty() ? t("defaultLegal") : u.m.config().legal.text();
    if (const std::string v = version_text(); !v.empty())
        text += " · " + v;
    const auto ls = u.wrap(text, st, w);
    if (draw)
        u.lines(x, y, w, ls, st);
    return u.height(ls.size(), st);
}

// The screen: the app's name, Settings and Install; the games' cards; the
// selected one's panel; the legal line.
void square_main(Ui &u) {
    Model &m = u.m;
    View &v = u.v;
    const Box c = square_content(u.look.width, u.look.height);
    v.scroll_max_ = 0; // nothing of it scrolls
    float y = c.y;
    // The game's logo (or the app's name) at the leading edge, the buttons
    // at the trailing one.
    const float buttons = 2 * kTouch + 8;
    const Image *logo = u.skin && u.skin->has(Tex::Logo) ? &(*u.skin)[Tex::Logo] : nullptr;
    if (logo && !logo->empty()) {
        const float k = std::min((c.w - buttons - 16) / float(logo->w), 52.0f / float(logo->h));
        const float lw = float(logo->w) * k, lh = float(logo->h) * k;
        const Rect box = u.sp.r(c.x, y + (kTouch - lh) / 2, lw, lh);
        u.cast("sqlogo", box, 6, 3, 0.6f, [&](Canvas &cv, Rect r) { cv.image(u.white(*logo), r); });
        u.c.image(*logo, box);
    } else {
        // The app's name alone: its tagline would crowd the line under it.
        const Style title{Face::SerifBold, 22, rgbf(0.95f, 0.82f, 0.55f), 2.5f, true};
        u.say(c.x + 2, y + (kTouch - u.line(title)) / 2,
              u.fit(u.m.title(), title, c.w - buttons - 16),
              {Face::SerifBold, 22, title.color, 2.5f});
    }
    sq_icon_button(
        u, c.x + c.w - kTouch, y, Glyph::Download, "menu:install", [&m] { install_start(m); },
        false);
    sq_icon_button(
        u, c.x + c.w - 2 * kTouch - 8, y, Glyph::Gear, "menu:settings",
        [&v] { v.settings_ = true; }, false);
    y += kTouch + 10;
    const Style caps = sq_caption(u, true);
    u.say(c.x + 2, y, u.fit(t("chooseGame"), caps, c.w), caps);
    y += u.line(caps) + 8;
    // The legal line at the foot; the cards and the panel share the rest.
    const float legal_h = sq_legal(u, c.x + 2, 0, c.w - 4, false);
    const float legal_y = c.y + c.h - legal_h;
    const float room = legal_y - 10 - y - kGap;
    const float card_h = std::clamp(room * 0.52f, 150.0f, 230.0f);
    const auto &entries = m.entries();
    const float cw = square_card_width(c.w, int(entries.size()));
    for (size_t i = 0; i < entries.size(); ++i)
        sq_card(u, entries[i], c.x + float(i) * (cw + kGap), y, cw, card_h);
    y += card_h + kGap;
    if (const Entry *e = m.selected())
        sq_details(u, *e, c.x, y, c.w, legal_y - 10 - y);
    sq_legal(u, c.x + 2, legal_y, c.w - 4, true);
}

// The square settings: the sections at the leading edge, the selected one's
// rows beside them (each a name over its choices), Done at the foot. With
// `draw` false only measured: how far the rows scroll.
float square_settings(Ui &u, const Box &b, bool draw) {
    Model &m = u.m;
    View &v = u.v;
    const float p = sq_pad(u), x = b.x + p, w = b.w - 2 * p;
    const SqInk ink = sq_ink(u);
    auto done = [&v] { v.settings_ = false, v.menu_ = false; };
    std::vector<std::pair<Section, std::string>> sections = {{Graphics, t("settingsGraphics")}};
    if (m.touch())
        sections.push_back({Touch, t("touchMode")});
    sections.push_back({Game, t("settingsGame")});
    sections.push_back({LanguageSection, t("languageLabel")});
    v.square_section_ = std::clamp(v.square_section_, 0, int(sections.size()) - 1);
    const Section section = sections[size_t(v.square_section_)].first;
    // The rows' column, between the head and the foot.
    const float top = b.y + p + kTouch + 10, bottom = b.y + b.h - p - kMain - 10;
    const float nav_w = std::min(132.0f, w * 0.3f);
    const float lx = x + nav_w + kGap, lw = x + w - lx;
    const Rect clip = u.sp.r(lx - 4, top, lw + 8, bottom - top);
    // With GPU layers (View::Layers) the rows are drawn alone, into a
    // picture as tall as they are (Part::Rows), and the rest without them
    // (Part::Base).
    const bool rows_part = v.part_ == View::Part::Rows, base_part = v.part_ == View::Part::Base;
    if (draw && !rows_part)
        sq_panel(u, "sqsettings", b.x, b.y, b.w, b.h, true);
    if (draw && base_part) {
        v.rows_ox_ = u.sp.ox - float(clip.x);
        v.rows_oy_ = u.sp.oy - float(clip.y);
        v.rows_s_ = u.sp.s;
        v.layers_.window = clip;
    }
    if (draw && !base_part) {
        const Rect all = rows_part ? Rect{0, 0, u.c.width(), u.c.height()} : clip;
        u.c.set_clip(all);
        u.hit_clip = all;
    }
    v.rows_top_ = top;
    const bool draw_rows = draw && !base_part;
    // Scrolled by whole pixels: every row then moves by the same number of
    // them, as the rows' layer does on the GPU.
    const float scroll = std::round(v.modal_scroll_ * u.sp.s) / u.sp.s;
    float y = top - scroll;
    const Style label = sq_label(u);
    auto row = [&](const std::string &name, const std::vector<std::string> &choices, int chosen,
                   const std::string &key, const std::function<void(int)> &choose) {
        const auto ls = u.wrap(name, label, lw);
        if (draw_rows)
            u.lines(lx, y, lw, ls, label);
        y += u.height(ls.size(), label) + 6;
        y += sq_segments(u, lx, y, lw, choices, chosen, key, choose, draw_rows) + 16;
    };
    // A name and its words, a button at the trailing edge.
    auto action = [&](const std::string &name, const std::string &detail, const std::string &button,
                      const std::string &key, std::function<void()> act) {
        const float bw = std::min(lw * 0.45f, sq_button_width(u, button));
        const float tw = lw - bw - 10;
        const auto ls = u.wrap(name, label, tw);
        const Style ds{Face::Mono, 12.5f, ink.muted};
        const float th = u.height(ls.size(), label) + (detail.empty() ? 0 : 4 + u.line(ds));
        const float h = std::max(kTouch, th);
        if (draw_rows) {
            u.lines(lx, y + (h - th) / 2, tw, ls, label);
            if (!detail.empty())
                u.say(lx, y + (h - th) / 2 + u.height(ls.size(), label) + 4,
                      u.fit(detail, ds, tw, Cut::Middle), ds);
            sq_button(u, lx + lw - bw, y + (h - kTouch) / 2, bw, button, key, std::move(act));
        }
        y += h + 16;
    };
    for (const Row &r : setting_rows(m))
        if (r.section == section)
            row(r.title, r.choices, r.chosen, "set:" + r.title, r.choose);
    if (section == Graphics)
        row(t("gpuSkin"), {t("gpuSkinOn"), t("off")}, m.gpu_skin() ? 0 : 1, "set:gpuskin",
            [&m](int i) { m.set_gpu_skin(i == 0); });
    if (section == Game) {
        const std::vector<std::string> roots = m.remembered_roots();
        action(t("gameFolders"), roots.empty() ? "" : location(roots[0]), t("addFolder"),
               "addfolder", [&m] { m.pick_folder(); });
        if (!m.profile_dir().empty() && Model::can_reveal())
            action(t("savesFolder"), location(m.profile_dir()), t("show"), "showsaves",
                   [&m] { m.reveal_saves(); });
        if (Model::can_transfer_saves()) {
            action(t("savesFolder"), "", t("exportSaves"), "exportsaves",
                   [&m] { m.export_saves(); });
            action("", "", t("importSaves"), "importsaves", [&m] { m.import_saves(); });
        }
        if (Model::can_share_logs())
            action(t("logsLabel"), "", t("sendLogs"), "sendlogs", [&m] { m.share_logs(); });
    }
    if (section == LanguageSection) {
        // The system's, then each language in its own name, two to a row.
        std::vector<std::pair<std::string, std::string>> items = {{"", t("languageSystem")}};
        for (const Language &l : languages())
            items.push_back({l.code, l.name});
        const float iw = (lw - 8) / 2;
        for (size_t i = 0; i < items.size(); ++i) {
            const float ix = lx + float(i % 2) * (iw + 8), iy = y + float(i / 2) * (kTouch + 8);
            if (draw_rows) {
                const std::string code = items[i].first;
                sq_option(u, ix, iy, iw, kTouch, items[i].second, code == chosen_language(),
                          "lang:" + code, [&m, code] { m.set_language(code); });
            }
        }
        y += float((items.size() + 1) / 2) * (kTouch + 8) + 8;
    }
    const float scroll_max = std::max(0.0f, y + scroll - 16 - bottom);
    v.rows_end_ = y + scroll;
    if (!draw)
        return scroll_max;
    u.c.reset_clip();
    u.hit_clip = {0, 0, 0, 0};
    if (rows_part)
        return scroll_max;
    // A rule where the rows go on under the foot: over the rows, so a layer
    // of its own when they are one.
    const Rect rule = u.sp.r(lx, bottom - 18, lw, 18);
    const std::vector<Stop> shade = {
        {0, alpha(u.skin ? skin_color::brown : theme::ink, 0)},
        {1, alpha(u.skin ? skin_color::brown : theme::ink, u.skin ? 0.18f : 0.9f)}};
    if (base_part) {
        v.layers_.rule_at = rule;
        v.make_layer(v.layers_.rule,
                     std::to_string(rule.w) + "x" + std::to_string(rule.h) + (u.skin ? "s" : "f"),
                     rule.w, rule.h, u.c.bgra(),
                     [&](Canvas &c) { c.gradient({0, 0, rule.w, rule.h}, shade); });
    } else if (scroll_max > v.modal_scroll_ + 1) {
        u.c.gradient(rule, shade);
    }
    // The sections, the head and the foot, over the rows.
    for (size_t i = 0; i < sections.size(); ++i) {
        const int idx = int(i);
        sq_option(
            u, x, top + float(i) * (kSection + 8), nav_w, kSection, sections[i].second,
            idx == v.square_section_, "section:" + std::to_string(i),
            [&v, idx] {
                v.square_section_ = idx;
                v.modal_scroll_ = 0;
            },
            16);
    }
    sq_dialog_head(u, x, b.y + p, w, t("settings"), done);
    const float dw = std::max(150.0f, sq_button_width(u, t("done")) + 20);
    const Style note = sq_body(u, 13, true);
    const auto nl = u.wrap(t("nextStart"), note, w - dw - 12);
    const float fy = b.y + b.h - p - kMain;
    u.lines(x, fy + (kMain - u.height(std::min<size_t>(nl.size(), 2), note)) / 2, w - dw - 12,
            std::vector<std::string>(nl.begin(), nl.begin() + long(std::min<size_t>(nl.size(), 2))),
            note);
    sq_main_button(u, x + w - dw, fy, dw, t("done"), "done", done);
    v.default_action_ = done;
    v.cancel_action_ = done;
    return scroll_max;
}

// GOG.com's panel, square: the account and the files' language at the
// leading edge, the games beside them, installer files at the foot. The
// flat look's panel and buttons in either look, as the panel has them.
// With `draw` false only measured: how far its columns scroll.
float square_gog(Ui &u, const Box &b, bool draw) {
    Model &m = u.m;
    View &v = u.v;
    const float p = 18, x = b.x + p, w = b.w - 2 * p;
    const Color orange = rgbf(0.98f, 0.66f, 0.30f);
    auto close = [&m] { m.hide_gog(); };
    const float top = b.y + p + kTouch + 10, bottom = b.y + b.h - p - kTouch - 10;
    const float left_w = std::clamp(w * 0.38f, 168.0f, 220.0f);
    const float rx = x + left_w + 14, rw = x + w - rx;
    const Rect clip = u.sp.r(b.x + 4, top, b.w - 8, bottom - top);
    if (draw) {
        sq_panel(u, "sqgog", b.x, b.y, b.w, b.h, true);
        u.c.set_clip(clip);
        u.hit_clip = clip;
    }
    const float y0 = top - v.modal_scroll_;
    // The leading column: the account, then the language of the files.
    float ly = y0;
    const auto &account = m.gog_account();
    if (!account) {
        const std::string label = m.gog_busy() ? t("gogSigningIn") : t("gogSignIn");
        if (draw) {
            gold_button(
                u, x, ly, left_w, label, "gog:signin", [&m] { m.gog_sign_in(); }, !m.gog_busy(),
                kMain);
            if (!m.gog_busy())
                v.default_action_ = [&m] { m.gog_sign_in(); };
        }
        ly += kMain + 12;
    } else {
        const Style head{Face::SansBold, 14, rgbf(0.56f, 0.85f, 0.60f)};
        const Style who{Face::Sans, 14, theme::text};
        const std::string name = account->empty() ? "" : *account;
        const float bh = 10 + u.line(head) + (name.empty() ? 0 : 2 + u.line(who)) + 8 + kTouch + 10;
        if (draw) {
            const Rect r = u.sp.r(x, ly, left_w, bh);
            u.c.rounded(r, int(10 * u.sp.s), rgbf(1, 1, 1, 0.05f));
            u.c.rounded(r, int(10 * u.sp.s), theme::stroke, 1);
            float cy = ly + 10;
            u.say(x + 12, cy, u.fit(t("gogSignedIn"), head, left_w - 24), head);
            cy += u.line(head) + 2;
            if (!name.empty()) {
                u.say(x + 12, cy, u.fit(name, who, left_w - 24), who);
                cy += u.line(who);
            }
            ghost_button(
                u, x + 10, cy + 8, left_w - 20, t("gogSignOut"), "gog:signout",
                [&m] { m.gog_sign_out(); }, kTouch, 15);
        }
        ly += bh + 14;
        const Style caps = sq_caption(Ui{u.v, u.c, u.m, u.density, u.sp, u.look, nullptr}, false);
        if (draw)
            u.say(x + 2, ly, u.fit(t("gogGameLanguage"), caps, left_w), caps);
        ly += u.line(caps) + 8;
        for (const std::string &code : m.gog_languages()) {
            std::string name2 = code;
            for (const Language &l : languages())
                if (l.code == code)
                    name2 = l.name;
            if (draw)
                sq_option(u, x, ly, left_w, kTouch, name2, code == m.gog_language(),
                          "gog:lang:" + code, [&m, code] { m.set_gog_language(code); });
            ly += kTouch + 6;
        }
    }
    // The trailing column: what the panel does, then each installer.
    float ry = y0;
    const Style body{Face::Sans, 14.5f, theme::dim, 0, false, 3};
    auto paragraph = [&](const std::string &text, const Style &st) {
        const auto ls = u.wrap(text, st, rw);
        if (draw)
            u.lines(rx, ry, rw, ls, st);
        ry += u.height(ls.size(), st) + 12;
    };
    paragraph(t("gogIntro"), body);
    const auto &owned = m.gog_owned();
    for (const InstallerSpec &i : m.config().installers) {
        const std::string name = i.title.text().empty() ? i.folder : i.title.text();
        const bool has = owned && owned->count(i.gog_id);
        std::string state = !account ? ""
                            : !owned ? (m.gog_busy() ? t("gogChecking") : "")
                            : has    ? t("gogOwned")
                                     : t("gogNotOwned");
        if (const int64_t size = m.gog_size(i.id); size > 0 && account)
            state += (state.empty() ? "" : " · ") + t("gogDownloadSize", {{"size", bytes(size)}});
        const Style ns{Face::SerifBold, 17, theme::text};
        const Style ss{Face::Sans, 13, has ? theme::gold : theme::faint};
        // The name and state over the button where the column is narrow.
        const float dw = has ? gold_width(u, t("gogDownload")) : 0;
        const bool beside = !has || rw - dw - 12 >= 150;
        const float tw = beside ? rw - 24 - (has ? dw + 10 : 0) : rw - 24;
        const auto nl = u.wrap(name, ns, tw);
        const auto sl = state.empty() ? std::vector<std::string>{} : u.wrap(state, ss, tw);
        const float th = u.height(nl.size(), ns) + (sl.empty() ? 0 : 3 + u.height(sl.size(), ss));
        const float h = beside ? std::max(68.0f, th + 20) : th + 20 + kTouch + 10;
        if (draw) {
            const Rect r = u.sp.r(rx, ry, rw, h);
            u.c.rounded(r, int(10 * u.sp.s), rgbf(1, 1, 1, has ? 0.07f : 0.04f));
            u.c.rounded(r, int(10 * u.sp.s), has ? alpha(theme::gold, 0.45f) : theme::stroke, 1);
            const float ty = beside ? ry + (h - th) / 2 : ry + 10;
            u.lines(rx + 12, ty, tw, nl, ns);
            u.lines(rx + 12, ty + u.height(nl.size(), ns) + 3, tw, sl, ss);
            if (has) {
                const std::string id = i.id;
                auto get = [&m, id] {
                    for (const InstallerSpec &s : m.config().installers)
                        if (s.id == id)
                            m.download_from_gog(s);
                };
                const float bx = beside ? rx + rw - 10 - dw : rx + 10;
                const float by = beside ? ry + (h - kTouch) / 2 : ry + h - 10 - kTouch;
                gold_button(u, bx, by, beside ? dw : rw - 20, t("gogDownload"), "gog:get:" + id,
                            get, true, kTouch);
            }
        }
        ry += h + 8;
    }
    if (!m.gog_error().empty())
        paragraph(m.gog_error(), {Face::Sans, 14, orange, 0, false, 3});
    const float scroll_max = std::max(0.0f, std::max(ly, ry) + v.modal_scroll_ - 8 - bottom);
    if (!draw)
        return scroll_max;
    u.c.reset_clip();
    u.hit_clip = {0, 0, 0, 0};
    if (scroll_max > v.modal_scroll_ + 1)
        u.c.gradient(u.sp.r(b.x + 4, bottom - 18, b.w - 8, 18),
                     {{0, alpha(theme::ink, 0)}, {1, alpha(theme::ink, 0.9f)}});
    sq_dialog_head(u, x, b.y + p, w, t("gogTitle"), close);
    // Installer files instead, and Cancel.
    const float fy = b.y + b.h - p - kTouch;
    const float cw = std::max(110.0f, sq_button_width(u, t("cancel")));
    ghost_button(
        u, x, fy, w - cw - 10, t("gogUseInstallers"), "gog:files",
        [&m] {
            m.hide_gog();
            m.pick_installer();
        },
        kTouch, 15);
    ghost_button(u, x + w - cw, fy, cw, t("cancel"), "gog:cancel", close, kTouch, 15);
    v.cancel_action_ = close;
    return scroll_max;
}

// An install under way, square: what it is, a thick bar, its steps, Cancel.
void square_progress(Ui &u, const Progress &p) {
    Model &m = u.m;
    View &v = u.v;
    const SqInk ink = sq_ink(u);
    // Its steps: the first one seen in this install (downloading or
    // unpacking), then the check against the manifest and the update.
    if (p.phase == Progress::Downloading || p.phase == Progress::Checking ||
        p.phase == Progress::Extracting)
        v.progress_first_ =
            p.phase == Progress::Downloading ? Progress::Downloading : Progress::Extracting;
    std::vector<Progress::Phase> steps;
    if (p.phase == Progress::Copying)
        steps = {Progress::Copying};
    else if (v.progress_first_ >= 0 || p.phase != Progress::Patching)
        steps = {Progress::Phase(v.progress_first_ >= 0 ? v.progress_first_ : Progress::Extracting),
                 Progress::Verifying, Progress::Patching};
    else
        steps = {Progress::Patching};
    const Progress::Phase now = p.phase == Progress::Checking ? Progress::Extracting : p.phase;
    std::string headline;
    switch (p.phase) {
    case Progress::Copying:
        headline = t("importing", {{"name", p.name}});
        break;
    case Progress::Checking:
        headline = t("checking", {{"name", p.name}});
        break;
    case Progress::Extracting:
        headline = t("installing", {{"name", p.name}});
        break;
    case Progress::Verifying:
        headline = t("verifying", {{"name", p.name}});
        break;
    case Progress::Downloading:
        headline = t("downloading", {{"name", p.name}});
        break;
    default:
        headline = t("patching", {{"name", p.name}});
        break;
    }
    const std::string caption = p.phase == Progress::Copying                 ? t("importTitle")
                                : p.phase == Progress::Downloading           ? t("gogTitle")
                                : v.progress_first_ == Progress::Downloading ? t("gogTitle")
                                                                             : t("installTitle");
    const Box c = square_content(u.look.width, u.look.height);
    const float bw = std::min(640.0f, c.w);
    const float pad = sq_pad(u), iw = bw - 2 * pad;
    const Style caps = sq_caption(u, false);
    const Style head = sq_heading(u, 27);
    auto hl = u.wrap(headline, head, iw);
    if (hl.size() > 2) {
        hl.resize(2);
        hl[1] = u.fit(hl[1] + "…", head, iw);
    }
    const Style pct{u.skin ? Face::Label : Face::SansBold, 15,
                    u.skin ? skin_color::navy : theme::gold};
    const Style counts{u.skin ? Face::Label : Face::Sans, 15, ink.muted};
    const Style step{u.skin ? Face::Label : Face::Sans, 16, ink.text};
    const Style mono{Face::Mono, 12, ink.muted};
    const float natural = pad + u.line(caps) + 10 + u.height(hl.size(), head) + 16 + 26 + 8 +
                          u.line(pct) + 16 + float(steps.size()) * 60 + 10 + u.line(mono) + 18 +
                          kTouch + pad;
    const Box b = square_dialog(u.look.width, u.look.height, natural);
    sq_panel(u, "sqprogress", b.x, b.y, b.w, b.h, true);
    const float x = b.x + pad;
    float y = b.y + pad;
    u.say(x, y, u.fit(caption, caps, iw), caps);
    y += u.line(caps) + 10;
    u.lines(x, y, iw, hl, head);
    y += u.height(hl.size(), head) + 16;
    // The bar, 26 points thick.
    const double f = std::clamp(p.fraction(), 0.0, 1.0);
    const Rect track = u.sp.r(x, y, iw, 26);
    u.c.rounded(track, track.h / 2, u.skin ? rgb(0x15100c) : rgbf(1, 1, 1, 0.10f));
    u.c.rounded(track, track.h / 2, u.skin ? alpha(skin_color::brown, 0.9f) : theme::stroke, 1);
    if (f > 0)
        u.c.rounded({track.x + 2, track.y + 2,
                     std::max(track.h - 4, int(float(track.w - 4) * float(f))), track.h - 4},
                    (track.h - 4) / 2,
                    {{0, rgb(0xf7de8c)}, {0.55f, rgb(0xc99a3e)}, {1, rgb(0x9a6e26)}});
    y += 26 + 8;
    const std::string percent = std::to_string(int(std::lround(f * 100))) + " %";
    u.say(x, y, percent, pct);
    const float pw = u.width(percent, pct) + 12;
    std::string amount = progress_of(p.bytes_done, p.bytes_total);
    if (p.files_total > 0)
        amount = file_of(p.files_done, p.files_total) + " · " + amount;
    u.say(x + pw, y, u.fit(amount, counts, iw - pw), counts, iw - pw, 1);
    y += u.line(pct) + 16;
    // The steps: done, under way, to come.
    const int at = int(std::find(steps.begin(), steps.end(), now) - steps.begin());
    for (int i = 0; i < int(steps.size()); ++i) {
        const bool current = i == at, done = i < at;
        const Rect r = u.sp.r(x, y, iw, 52);
        if (current) {
            u.c.rounded(r, int(8 * u.sp.s),
                        u.skin ? rgbf(0.10f, 0.08f, 0.06f, 0.10f) : rgbf(1, 1, 1, 0.07f));
            u.c.rounded(r, int(8 * u.sp.s),
                        u.skin ? alpha(skin_color::brown, 0.7f) : alpha(theme::gold, 0.4f), 1);
        }
        const Rect dot = u.sp.r(x + 14, y + 13, 26, 26);
        const Color gold = u.skin ? rgb(0xb07a22) : theme::gold;
        if (done) {
            u.c.rounded(dot, dot.h / 2, gold);
            sq_glyph(u, Glyph::Check, x + 14 + 3, y + 13 + 3, 20,
                     u.skin ? skin_color::cream : theme::ink);
        } else if (current) {
            u.c.rounded(dot, dot.h / 2, gold, std::max(2, int(3 * u.sp.s)));
            const Rect in = u.sp.r(x + 14 + 8, y + 13 + 8, 10, 10);
            u.c.rounded(in, in.h / 2, gold);
        } else {
            u.c.rounded(dot, dot.h / 2, alpha(ink.muted, 0.6f), std::max(1, int(2 * u.sp.s)));
        }
        Style st = step;
        if (!current && !done)
            st.color = ink.muted;
        if (current)
            st.face = u.skin ? Face::Label : Face::SansBold;
        u.say(x + 54, y + (52 - u.line(st)) / 2, u.fit(t(phase_key(steps[size_t(i)])), st, iw - 64),
              st);
        y += 60;
    }
    y += 2;
    u.say(x, y, u.fit(p.current.empty() ? " " : p.current, mono, iw, Cut::Middle), mono);
    // Cancel at the foot.
    const float cw = std::max(150.0f, sq_button_width(u, t("cancel")));
    auto cancel = [&m] { m.cancel_import(); };
    sq_button(u, x + iw - cw, b.y + b.h - pad - kTouch, cw, t("cancel"), "cancel", cancel);
    v.cancel_action_ = cancel;
}

// What a drag over the window shows: where to let go and what happens.
void drop_overlay(Ui &u) {
    const float W = u.look.width, H = u.look.height;
    u.c.fill({0, 0, u.c.width(), u.c.height()}, alpha(theme::ink, 0.72f));
    const Rect r = u.sp.r(18, 18, W - 36, H - 36);
    const Color gold = alpha(theme::gold, 0.85f);
    const int t = std::max(1, int(2 * u.sp.s)), dash = int(10 * u.sp.s), gap = int(7 * u.sp.s),
              rad = int(22 * u.sp.s);
    for (int x = r.x + rad; x < r.x + r.w - rad; x += dash + gap) {
        const int len = std::min(dash, r.x + r.w - rad - x);
        u.c.fill({x, r.y, len, t}, gold);
        u.c.fill({x, r.y + r.h - t, len, t}, gold);
    }
    for (int y = r.y + rad; y < r.y + r.h - rad; y += dash + gap) {
        const int len = std::min(dash, r.y + r.h - rad - y);
        u.c.fill({r.x, y, t, len}, gold);
        u.c.fill({r.x + r.w - t, y, t, len}, gold);
    }
    const Style st{Face::SerifBold, 20, theme::text};
    const auto ls = u.wrap(::launcher::native::t("dropHint"), st, W - 80);
    u.lines(40, (H - u.height(ls.size(), st)) / 2, W - 80, ls, st, 0.5f);
}

} // namespace

bool View::make_layer(Layer &l, const std::string &key, int w, int h, bool bgra,
                      const std::function<void(Canvas &)> &paint) {
    const std::string k = key + (bgra ? ":b" : ":r") + ":" + std::to_string(w) + "x" + std::to_string(h);
    if (l.key == k && l.w == w && l.h == h)
        return false;
    // Over black a pixel is its colour times its coverage; over white that
    // plus what of the white shows through, 255 - coverage.
    Canvas black, white;
    black.resize(w, h, bgra);
    white.resize(w, h, bgra);
    black.clear({0, 0, 0, 255});
    white.clear({255, 255, 255, 255});
    paint(black);
    paint(white);
    l.px.resize(size_t(w) * size_t(h) * 4);
    const uint8_t *pb = black.pixels(), *pw = white.pixels();
    for (size_t i = 0; i < size_t(w) * size_t(h); ++i) {
        const uint8_t *b = pb + i * 4, *wt = pw + i * 4;
        const int through = (int(wt[0]) - b[0] + int(wt[1]) - b[1] + int(wt[2]) - b[2] + 1) / 3;
        const int a = std::clamp(255 - through, 0, 255);
        uint8_t *o = &l.px[i * 4];
        o[0] = uint8_t(std::min<int>(b[0], a));
        o[1] = uint8_t(std::min<int>(b[1], a));
        o[2] = uint8_t(std::min<int>(b[2], a));
        o[3] = uint8_t(a);
    }
    l.w = w;
    l.h = h;
    l.key = k;
    ++l.gen;
    return true;
}

// A square window's settings as GPU layers (Layers): the frame without the
// rows drawn only when something in it changed, the rows once per state of
// theirs, and each frame only the scroll and the hit regions moved.
bool View::draw_layered(Canvas &canvas, float density) {
    if (!settings_ || !model_.has_scanned() || model_.importing() || model_.gog_shown() ||
        !model_.notice().empty() || drag_ || menu_)
        return false;
    const float W = float(canvas.width()) / density, H = float(canvas.height()) / density;
    const std::shared_ptr<const Skin> skin = model_.skin();
    const Look look = choose_look(W, H, skin != nullptr);
    if (!look.square)
        return false;
    Ui u{*this,
         canvas,
         model_,
         density,
         Space{0, 0, density * look.scale},
         look,
         look.skinned ? skin.get() : nullptr};
    const Box b = square_dialog(W, H, H);
    char rkey[256];
    snprintf(rkey, sizeof rkey, "%dx%d%s %.3f %llu %p %d %s|%s", canvas.width(), canvas.height(),
             canvas.bgra() ? "b" : "r", double(density), (unsigned long long)epoch_,
             static_cast<const void *>(skin.get()), square_section_, hover_.c_str(),
             pressed_.c_str());
    // How far the rows scroll: measured once per state of theirs.
    if (rows_key_ != rkey) {
        const float keep = modal_scroll_;
        rows_max_ = square_settings(u, b, false);
        modal_scroll_ = keep;
    }
    // Rows that all fit need no layer: the frame changes only on a press.
    if (rows_max_ <= 0) {
        rows_key_.clear();
        return false;
    }
    if (modal_shown_ != "sqsettings")
        modal_shown_ = "sqsettings", modal_scroll_ = 0;
    modal_scroll_ = std::clamp(modal_scroll_, 0.0f, rows_max_);
    modal_scroll_max_ = rows_max_;
    const bool rule = rows_max_ > modal_scroll_ + 1;
    char key[400];
    snprintf(key, sizeof key, "%s %p %.2f %d", rkey, static_cast<const void *>(model_.selected()),
             double(scroll_), rule ? 1 : 0);
    layers_.base_changed = base_key_ != key;
    if (layers_.base_changed) {
        part_ = Part::Base;
        draw(canvas, density);
        part_ = Part::All;
        base_regions_ = regions_;
        base_default_ = default_action_;
        base_cancel_ = cancel_action_;
        base_key_ = key;
    }
    // The rows: over black and over white once per state, their regions
    // kept in the picture's own pixels.
    const Rect win = layers_.window;
    const int lh = std::max(win.h, int(std::ceil((rows_end_ - rows_top_ + 16) * rows_s_)));
    if (rows_key_ != rkey || layers_.rows.w != win.w || layers_.rows.h != lh) {
        const float keep = modal_scroll_;
        modal_scroll_ = 0;
        bool first = true;
        make_layer(layers_.rows, rkey, win.w, lh, canvas.bgra(), [&](Canvas &c) {
            Ui ru{*this, c, model_, density, Space{rows_ox_, rows_oy_, rows_s_}, look, u.skin};
            regions_.clear();
            part_ = Part::Rows;
            square_settings(ru, b, true);
            part_ = Part::All;
            if (first)
                rows_regions_ = regions_;
            first = false;
        });
        modal_scroll_ = keep;
        rows_key_ = rkey;
    }
    const int off = std::clamp(int(std::round(modal_scroll_ * rows_s_)), 0,
                               std::max(0, layers_.rows.h - 1));
    regions_ = base_regions_;
    default_action_ = base_default_;
    cancel_action_ = base_cancel_;
    for (const Region &r : rows_regions_) {
        const int l = std::max(r.r.x + win.x, win.x), t = std::max(r.r.y + win.y - off, win.y);
        const int rr = std::min(r.r.x + r.r.w + win.x, win.x + win.w),
                  bb = std::min(r.r.y + r.r.h + win.y - off, win.y + win.h);
        if (rr > l && bb > t)
            regions_.push_back({{l, t, rr - l, bb - t}, r.key, r.action, r.enabled});
    }
    layers_.offset = off;
    layers_.rule_shown = rule;
    layers_.on = true;
    return true;
}

void View::draw(Canvas &canvas, float density) {
    if (part_ == Part::All) {
        if (layering_ && draw_layered(canvas, density))
            return;
        layers_.on = false;
        base_key_.clear();
    }
    regions_.clear();
    default_action_ = nullptr;
    cancel_action_ = nullptr;
    canvas.reset_clip();
    canvas.clear({0, 0, 0, 255});
    const float W = float(canvas.width()) / density, H = float(canvas.height()) / density;
    const std::shared_ptr<const Skin> skin = model_.skin();
    const Look look = choose_look(W, H, skin != nullptr);
    Ui u{*this,
         canvas,
         model_,
         density,
         Space{0, 0, density * look.scale},
         look,
         look.skinned ? skin.get() : nullptr};
    if (!model_.has_scanned()) {
        // Until the first search has found the games (and with them the
        // textures of the game's own look): plain black, not a moment of the
        // flat look.
        return;
    }
    const Entry *e = model_.selected();
    // The window's own points, for what lies over the whole of it.
    Ui window{*this, canvas, model_, density, Space{0, 0, density}, choose_look(W, H, false),
              u.skin};
    window.look.width = W;
    window.look.height = H;
    // The dialog over the screen, if any, and the dim it lays over it.
    const bool importing = bool(model_.importing());
    const char *over = importing                ? "import"
                       : model_.gog_shown()     ? "gog"
                       : settings_ && !u.skin   ? "flatsettings"
                       : settings_              ? "settings"
                                                : nullptr;
    const bool brown = u.skin && (importing || (settings_ && !model_.gog_shown()));
    const Color dim = brown ? rgbf(0.063f, 0.031f, 0.012f, 0.62f) : rgbf(0, 0, 0, 0.55f);
    // The flat look's progress lays its own dim, but for a square window's.
    const bool dims = over && !(importing && !u.skin && !look.square);
    // The screen under a dialog is the same from frame to frame while the
    // dialog scrolls: kept once drawn (the dialog covers its buttons).
    char key[160] = "";
    if (over)
        snprintf(key, sizeof key, "%s %dx%d%s %.3f %llu %p %p %.2f", over, canvas.width(),
                 canvas.height(), canvas.bgra() ? "b" : "r", double(density), (unsigned long long)epoch_,
                 static_cast<const void *>(skin.get()), static_cast<const void *>(e),
                 double(scroll_));
    if (!over || underlay_key_ != key || !canvas.restore(underlay_)) {
        if (look.square) {
            if (u.skin)
                skin_backdrop(u, e);
            else
                flat_backdrop(u, e);
            square_main(u);
        } else if (u.skin) {
            skin_backdrop(u, e);
            skin_wide(u);
        } else {
            flat_backdrop(u, e);
            if (look.wide)
                flat_wide(u);
            else
                flat_narrow(u);
        }
        if (dims)
            canvas.fill({0, 0, canvas.width(), canvas.height()}, dim);
        if (over) {
            canvas.save(underlay_);
            underlay_key_ = key;
        } else if (!underlay_.empty()) {
            std::vector<uint8_t>().swap(underlay_);
            underlay_key_.clear();
        }
    }
    // The dialogs over the screen: scaled down when the window is small.
    auto modal = [&](float nw, float nh) {
        const float k = modal_scale(W, H, nw, nh);
        return Ui{*this,
                  canvas,
                  model_,
                  density,
                  Space{(float(canvas.width()) - nw * k * density) / 2,
                        (float(canvas.height()) - nh * k * density) / 2, k * density},
                  look,
                  u.skin};
    };
    // A tall dialog: no smaller than its width allows (a little less, to
    // spare a scroll), its top following the scroll when it still does not
    // fit. A different dialog starts at its top.
    float scroll_max = 0;
    auto scrolled = [&](const char *name, float nw, float nh) {
        if (modal_shown_ != name)
            modal_shown_ = name, modal_scroll_ = 0;
        const float kw = std::min(1.0f, (W - 32) / nw), kh = (H - 32) / nh;
        const float k = std::max(0.05f, std::min(kw, std::max(kh, 0.9f * kw)));
        float top = (H - nh * k) / 2;
        if (nh * k > H - 32) {
            scroll_max = nh * k - (H - 32);
            modal_scroll_ = std::clamp(modal_scroll_, 0.0f, scroll_max);
            top = 16 - modal_scroll_;
        }
        return Ui{*this,
                  canvas,
                  model_,
                  density,
                  Space{(float(canvas.width()) - nw * k * density) / 2, top * density, k * density},
                  look,
                  u.skin};
    };
    // A square window's dialogs (Look::square), their rows scrolled where
    // they run past the foot.
    auto square_scroll = [&](const char *name, float max) {
        if (modal_shown_ != name)
            modal_shown_ = name, modal_scroll_ = 0;
        scroll_max = max;
        modal_scroll_ = std::clamp(modal_scroll_, 0.0f, scroll_max);
    };
    if (!model_.importing())
        progress_first_ = -1;
    if (const auto &p = model_.importing(); p && look.square) {
        settings_ = menu_ = false;
        window.hit({0, 0, canvas.width(), canvas.height()}, "modal", nullptr);
        square_progress(u, *p);
    } else if (model_.gog_shown() && look.square) {
        settings_ = menu_ = false;
        // The flat look's panel, as the GOG panel has in either look.
        Ui flat{*this, canvas, model_, density, u.sp, look, nullptr};
        const Box b = square_dialog(W, H, H);
        square_scroll("sqgog", square_gog(flat, b, false));
        window.hit({0, 0, canvas.width(), canvas.height()}, "modal", nullptr);
        square_gog(flat, b, true);
    } else if (settings_ && look.square) {
        const Box b = square_dialog(W, H, H);
        square_scroll("sqsettings", square_settings(u, b, false));
        window.hit({0, 0, canvas.width(), canvas.height()}, "modal", nullptr);
        square_settings(u, b, true);
    } else if (const auto &p = model_.importing()) {
        settings_ = menu_ = false;
        if (u.skin) {
            Ui mu = modal(900, 460);
            mu.hit({0, 0, canvas.width(), canvas.height()}, "modal", nullptr);
            skin_progress(mu, *p);
        } else {
            window.hit({0, 0, canvas.width(), canvas.height()}, "modal", nullptr);
            flat_progress(window, *p);
        }
    } else if (model_.gog_shown()) {
        settings_ = menu_ = false;
        // Its height from a pass that only measures.
        Ui probe = modal(620, 900);
        const float natural = gog_panel(probe, 900, false);
        Ui mu = scrolled("gog", 620, natural);
        window.hit({0, 0, canvas.width(), canvas.height()}, "modal", nullptr);
        gog_panel(mu, natural, true);
    } else if (settings_ && !u.skin) {
        Ui probe = modal(640, 2000);
        const float natural = flat_settings(probe, 2000, false);
        Ui mu = scrolled("flatsettings", 640, natural);
        window.hit({0, 0, canvas.width(), canvas.height()}, "modal", nullptr);
        flat_settings(mu, natural, true);
    } else if (settings_ && u.skin) {
        // Its height from a pass that only measures.
        Ui probe = modal(860, 860);
        const float natural = std::max(720.0f, skin_settings(probe, 0, false));
        Ui mu = scrolled("settings", 860, natural);
        mu.hit({0, 0, canvas.width(), canvas.height()}, "modal", nullptr);
        skin_settings(mu, natural, true);
        if (menu_)
            language_menu(mu);
    } else {
        settings_ = false;
        menu_ = false;
    }
    modal_scroll_max_ = scroll_max;
    if (scroll_max <= 0)
        modal_shown_.clear();
    if (!model_.notice().empty())
        alert(window, model_.notice());
    if (drag_ && !model_.importing())
        drop_overlay(window);
}

const View::Region *View::at(float x, float y) const {
    for (auto it = regions_.rbegin(); it != regions_.rend(); ++it)
        if (it->r.contains(int(x), int(y)))
            return &*it;
    return nullptr;
}

bool View::update_hover() {
    const Region *r = at(mx_, my_);
    const std::string key = r && r->enabled && r->action ? r->key : "";
    if (key == hover_)
        return false;
    hover_ = key;
    return true;
}

bool View::pointer(float x, float y) {
    mx_ = x;
    my_ = y;
    return update_hover();
}

bool View::press(float x, float y) {
    pointer(x, y);
    const Region *r = at(x, y);
    pressed_ = r && r->enabled && r->action ? r->key : "";
    return true;
}

bool View::release(float x, float y) {
    pointer(x, y);
    const Region *r = at(x, y);
    const std::string was = pressed_;
    pressed_.clear();
    if (r && r->enabled && r->action && r->key == was) {
        // Copied: the action may redraw, which replaces the regions.
        const std::function<void()> action = r->action;
        changed();
        action();
    }
    return true;
}

bool View::leave() {
    mx_ = my_ = -1;
    pressed_.clear();
    return update_hover();
}

bool View::wheel(float lines) {
    if (modal_scroll_max_ > 0) {
        modal_scroll_ = std::clamp(modal_scroll_ + lines * 40, 0.0f, modal_scroll_max_);
        return true;
    }
    if (scroll_max_ <= 0)
        return false;
    scroll_ = std::clamp(scroll_ + lines * 40, 0.0f, scroll_max_);
    return true;
}

bool View::key(uint32_t key, uint16_t mods) {
    changed();
    const bool ctrl = (mods & SDL_KMOD_CTRL) != 0;
    const bool modal = model_.importing() || settings_ || !model_.notice().empty();
    switch (key) {
    case SDLK_RETURN:
    case SDLK_KP_ENTER:
        if (default_action_) {
            const std::function<void()> act = default_action_;
            act();
        }
        return true;
    case SDLK_ESCAPE:
        if (cancel_action_) {
            const std::function<void()> act = cancel_action_;
            act();
        }
        return true;
    case SDLK_UP:
    case SDLK_DOWN:
        // Arrow keys move through the list.
        if (modal)
            return false;
        model_.step(key == SDLK_UP ? -1 : 1);
        return true;
    case SDLK_O:
        if (!ctrl || modal)
            return false;
        model_.pick_folder();
        return true;
    case SDLK_Q:
        if (!ctrl)
            return false;
        model_.quit();
        return true;
    case SDLK_COMMA:
        // Ctrl+, opens Settings, as an app's preferences.
        if (!ctrl || model_.importing() || !model_.skin())
            return false;
        settings_ = true;
        return true;
    default:
        return false;
    }
}

bool View::dragging(bool on) {
    if (drag_ == on)
        return false;
    changed();
    drag_ = on && !model_.importing();
    return true;
}

} // namespace launcher::native
