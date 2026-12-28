// platform_ui_desktop.cpp - the SDL host on desktop and Android. Desktop
// uses a resizable window and file picker; Android uses fullscreen touch, or
// a resizable window on a desktop-class device (a Chromebook).
#include "platform_ui.h"

#include "../game_path.h"

#if defined(__APPLE__)
#include "../../runtime/layout.h"
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <stdio.h>
#include <string.h>
#endif

#ifdef __ANDROID__
#include "../audio.h"
#include "../../mods/settings_file.h"
#include "../present.h"
#include "game_config.h"
#include <android/log.h>
#include "../controls/json.h"
#include "../../runtime/native_seam.h"
#include <mutex>
#include <fstream>
#include <iterator>
#include <fcntl.h>
#include <filesystem>
#include <time.h>
#include <jni.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <thread>
#include <vector>
#include <unistd.h>

namespace {
// RecompActivity, resolved once and held as a global ref: FindClass from the
// SDL thread (where the haptic calls below run) sees only the system class
// loader, not the app's, unless the class is already cached from onCreate's
// thread. The launcher's own JNI (launcher_platform_android.cpp) caches its
// own reference the same way; this file needs its own because the two never
// share a translation unit.
jclass g_haptics_activity = nullptr;

JNIEnv *haptics_env() {
    return static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv());
}

// A pending exception (a missing class/method, or one the Java side threw)
// would abort the next unrelated JNI call on this thread if left in place.
// Logs it once per call site (`*logged`), so a call made every frame does not
// spam logcat, clears it, and reports whether one was pending.
bool jni_failed(JNIEnv *env, const char *what, bool *logged) {
    if (!env->ExceptionCheck())
        return false;
    if (!*logged) {
        *logged = true;
        __android_log_write(ANDROID_LOG_ERROR, "recomp", what);
        env->ExceptionDescribe();
    }
    env->ExceptionClear();
    return true;
}

// The cached RecompActivity class, or null when it cannot be resolved.
jclass haptics_activity_class(JNIEnv *env) {
    if (!g_haptics_activity) {
        static bool logged = false;
        jclass local = env->FindClass("dev/recompkit/RecompActivity");
        if (jni_failed(env, "[haptics] FindClass(RecompActivity) failed", &logged) || !local)
            return nullptr;
        g_haptics_activity = static_cast<jclass>(env->NewGlobalRef(local));
        env->DeleteLocalRef(local);
    }
    return g_haptics_activity;
}

// A desktop-class device: a Chromebook, Android's desktop, or a keyboard and
// mouse attached at start (RecompActivity.desktopForm, handed over as
// RECOMP_ANDROID_DESKTOP before SDL_main). It plays as the desktop builds do:
// in a window the player sizes, with the desktop's defaults and interface
// mods and no on-screen controls unless asked for. RECOMP_DEVICE_FORM=desktop
// or touch (switches.txt) overrides it. Read once.
bool android_desktop() {
    static const bool desktop = [] {
        if (const char *form = getenv("RECOMP_DEVICE_FORM"); form && *form)
            return strcmp(form, "desktop") == 0;
        const char *v = getenv("RECOMP_ANDROID_DESKTOP");
        return v && strcmp(v, "1") == 0;
    }();
    return desktop;
}

// Each line of `buf` (with what the last call left in `line`) to logcat.
void logcat_lines(std::string &line, const char *buf, ssize_t n) {
    for (ssize_t i = 0; i < n; ++i) {
        if (buf[i] == '\n') {
            __android_log_write(ANDROID_LOG_INFO, "recomp", line.c_str());
            line.clear();
        } else
            line.push_back(buf[i]);
    }
}

// The runs the Logs folder keeps: host-<start>.log (and the parts a long run
// goes on in, host-<start>.<n>.log), the newest ten. A name's run is its part
// up to the first dot.
void prune_logs(const std::string &dir, size_t keep) {
    std::error_code ec;
    std::vector<std::string> runs;
    for (const auto &e : std::filesystem::directory_iterator(dir, ec)) {
        const std::string name = e.path().filename().string();
        if (name.rfind("host-", 0) == 0)
            runs.push_back(name.substr(0, name.find('.')));
    }
    std::sort(runs.begin(), runs.end()); // the names sort by time
    runs.erase(std::unique(runs.begin(), runs.end()), runs.end());
    for (size_t i = 0; i + keep < runs.size(); ++i)
        for (const auto &e : std::filesystem::directory_iterator(dir, ec)) {
            const std::string name = e.path().filename().string();
            if (name.rfind(runs[i] + ".", 0) == 0)
                std::filesystem::remove(e.path(), ec);
        }
}

int open_log(const std::string &path) {
    return open(path.c_str(), O_WRONLY | O_CREAT | O_APPEND | O_CLOEXEC, 0644);
}

// An app has no console: the host's stdout and stderr go to a file a player
// can send (<the app's files>/Logs/host-<start>.log, the newest ten runs;
// the launcher's Settings share them, RecompActivity.shareLogs) and to
// logcat (tag "recomp"), a line at a time. The descriptors are the file
// itself, so what a crash prints on its way out is in it; a thread follows
// the file into logcat. Past 32 MB a run goes on in a second part and
// further parts replace it: the start and the end are kept, a flood (one
// line a frame) costs at most 64 MB. Once a process: a game module's copy
// finds RECOMP_HOST_LOG_FILE set.
void redirect_stdio_to_logcat() {
    static bool done = false;
    if (done || getenv("RECOMP_HOST_LOG_FILE"))
        return;
    done = true;
    setvbuf(stdout, nullptr, _IOLBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);
    const char *external = SDL_GetAndroidExternalStoragePath();
    std::string dir, base;
    int out = -1;
    if (external && *external) {
        dir = std::string(external) + "/Logs";
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        prune_logs(dir, 9);
        char name[48];
        const time_t now = time(nullptr);
        struct tm tm{};
        localtime_r(&now, &tm);
        strftime(name, sizeof name, "host-%Y-%m-%d_%H%M%S", &tm);
        base = dir + "/" + name;
        out = open_log(base + ".log");
    }
    if (out < 0) {
        // No files folder: logcat alone, through a pipe.
        int fds[2];
        if (pipe(fds) != 0)
            return;
        dup2(fds[1], STDOUT_FILENO);
        dup2(fds[1], STDERR_FILENO);
        close(fds[1]);
        std::thread([fd = fds[0]]() {
            std::string line;
            char buf[1024];
            ssize_t n;
            while ((n = read(fd, buf, sizeof buf)) > 0)
                logcat_lines(line, buf, n);
        }).detach();
        return;
    }
    setenv("RECOMP_HOST_LOG_FILE", (base + ".log").c_str(), 1);
    dup2(out, STDOUT_FILENO);
    dup2(out, STDERR_FILENO);
    close(out);
    std::thread([base]() {
        constexpr off_t kPart = 32 << 20;
        int part = 1;
        std::string path = base + ".log";
        int in = open(path.c_str(), O_RDONLY | O_CLOEXEC);
        std::string line;
        char buf[4096];
        off_t size = 0;
        while (in >= 0) {
            const ssize_t n = read(in, buf, sizeof buf);
            if (n > 0) {
                size += n;
                logcat_lines(line, buf, n);
                continue;
            }
            if (size < kPart) {
                usleep(50 * 1000);
                continue;
            }
            // The next part, the one before it (not the first) dropped.
            const std::string next = base + "." + std::to_string(part + 1) + ".log";
            const int fd = open_log(next);
            if (fd < 0) {
                usleep(50 * 1000);
                continue;
            }
            dup2(fd, STDOUT_FILENO);
            dup2(fd, STDERR_FILENO);
            close(fd);
            while ((size = read(in, buf, sizeof buf)) > 0) // what came before the switch
                logcat_lines(line, buf, size);
            close(in);
            if (part > 1)
                unlink(path.c_str());
            ++part;
            path = next;
            size = 0;
            in = open(path.c_str(), O_RDONLY | O_CLOEXEC);
        }
    }).detach();
}
} // namespace
#endif

void platform_ui_init_hints() {
#ifdef __ANDROID__
    redirect_stdio_to_logcat();
    // SDL_HINT_ORIENTATIONS is set per device class in platform_ui_create_window
    // instead of here: reading the display needs SDL_Init, which has not run
    // yet at this point, and SDLActivity only reads the hint once, from
    // Android_CreateWindow.
    // The shared touch mapper generates mouse events itself.
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
#endif
    // A click that brings the window forward reaches the game in the same
    // event, rather than being swallowed as the activating click.
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "0");
}

GamePath platform_ui_resolve_game(const char *flag, std::string *error) {
    if (error)
        error->clear();
    return game_path_resolve(flag); // an empty result means: show the picker
}

#ifdef __ANDROID__
namespace {
void hand_over_pause_save(); // below
}
#endif

SDL_Window *platform_ui_create_window(const char *title, int window_w, int window_h, int min_w,
                                      int min_h, SDL_WindowFlags surface_flag, int *window_mode) {
#ifdef __ANDROID__
    // App lifecycle events go to watchers even when SDL cannot pump while
    // backgrounded. Match the mobile host's audio/presenter suspension seam.
    static bool watching = false;
    if (!watching) {
        SDL_AddEventWatch(
            [](void *, SDL_Event *event) {
                platform_ui_handle_lifecycle(*event);
                return true;
            },
            nullptr);
        watching = true;
        hand_over_pause_save();
    }
    // A phone rotates live between portrait and landscape; a tablet stays
    // landscape. This has to run here rather than in platform_ui_init_hints:
    // SDL_GetDisplayBounds needs SDL_Init (already done by the time this
    // runs) and, more importantly, SDLActivity.setOrientationBis reads
    // SDL_HINT_ORIENTATIONS exactly once, from Android_CreateWindow - so the
    // hint has to be current right before the SDL_CreateWindow call below.
    // The window is resizable so that call takes its "both orientations
    // allowed" branch: with only Landscape hinted that still resolves to one
    // landscape-only request (SCREEN_ORIENTATION_USER_LANDSCAPE), and with
    // Landscape and Portrait both hinted it asks for
    // SCREEN_ORIENTATION_FULL_USER, a live, sensor-driven orientation - a
    // fixed (non-resizable) window would instead freeze to whichever
    // orientation the window happened to be created in and never rotate
    // again. RecompActivity.onCreate locks a tablet to landscape before SDL
    // ever runs; hinting landscape-only here on top of that keeps SDL from
    // ever asking the system for something wider once its own window exists.
    if (android_desktop()) {
        // A window on a Chromebook's desktop: the system places and sizes it
        // (the manifest's <layout> gives its first size), the player resizes
        // it and the presenter letterboxes the game in it, as on a desktop.
        // No orientation is asked for, so the window stays freely resizable.
        SDL_SetHint(SDL_HINT_ORIENTATIONS, "LandscapeLeft LandscapeRight Portrait PortraitUpsideDown");
        if (window_mode)
            *window_mode = 0;
        return SDL_CreateWindow(title, window_w, window_h,
                                surface_flag | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_RESIZABLE);
    }
    SDL_Rect bounds = {0, 0, 0, 0};
    SDL_GetDisplayBounds(SDL_GetPrimaryDisplay(), &bounds);
    const float scale = SDL_GetDisplayContentScale(SDL_GetPrimaryDisplay());
    const float smallest_side_pt =
        (float)(bounds.w < bounds.h ? bounds.w : bounds.h) / (scale > 0 ? scale : 1.0f);
    // A phone turns to portrait only where the game plays in it too
    // (game.toml [ios] portrait, as an iPhone keeps to it).
    SDL_SetHint(SDL_HINT_ORIENTATIONS, smallest_side_pt < 600 && RECOMP_IOS_PORTRAIT
                                           ? "LandscapeLeft LandscapeRight Portrait"
                                           : "LandscapeLeft LandscapeRight");
    if (window_mode)
        *window_mode = 2;
    return SDL_CreateWindow(title, 0, 0,
                            surface_flag | SDL_WINDOW_FULLSCREEN | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                SDL_WINDOW_RESIZABLE);
#else
    SDL_Window *w = SDL_CreateWindow(title, window_w, window_h,
                                     surface_flag | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                                         SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIDDEN);
    if (!w)
        return nullptr;
    SDL_SetWindowMinimumSize(w, min_w, min_h);
    SDL_SetWindowPosition(w, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
    if (window_mode)
        *window_mode = 0;
    return w;
#endif
}

#ifdef __ANDROID__
// The game may be closed from the recents screen without reaching its own
// exit, which is where it writes its settings (the chosen profile, the
// options), so it saves them going to the background, as on iOS
// (platform_ui_ios.mm save_before_background). Not from the lifecycle events:
// SDL sends those from inside its event pump on the game's thread and goes on
// to block that pump until the app comes back, so the game never reaches the
// frame that saves (recomp_app_background). The activity asks instead, from
// its onPause before SDL hears of the pause (RecompActivity.onPause), with
// this copy's function (a game module has its own host), and waits there.
void host_pgo_write(); // sdl/main.cpp: an instrumented build's profile
namespace {
void pause_save() {
    recomp_app_background();
    host_pgo_write();
}

void hand_over_pause_save() {
    static bool logged = false;
    JNIEnv *env = haptics_env();
    jclass cls = env ? haptics_activity_class(env) : nullptr;
    if (!cls)
        return;
    jmethodID m = env->GetStaticMethodID(cls, "setPauseSave", "(J)V");
    if (jni_failed(env, "[pause] GetStaticMethodID(setPauseSave) failed", &logged) || !m)
        return;
    env->CallStaticVoidMethod(cls, m, jlong(reinterpret_cast<intptr_t>(&pause_save)));
    jni_failed(env, "[pause] setPauseSave failed", &logged);
}
} // namespace

extern "C" JNIEXPORT void JNICALL Java_dev_recompkit_RecompActivity_nativePauseSave(JNIEnv *, jclass, jlong fn) {
    if (auto save = reinterpret_cast<void (*)()>(static_cast<intptr_t>(fn)))
        save();
}
#endif

bool platform_ui_handle_lifecycle(const SDL_Event &event) {
#ifdef __ANDROID__
    switch (event.type) {
    case SDL_EVENT_WILL_ENTER_BACKGROUND:
    case SDL_EVENT_DID_ENTER_BACKGROUND:
    case SDL_EVENT_TERMINATING:
        host_present_suspend(true);
        host_audio_pause(true);
        return true;
    case SDL_EVENT_DID_ENTER_FOREGROUND:
        host_audio_pause(false);
        host_present_suspend(false);
        return true;
    default:
        break;
    }
#else
    (void)event;
#endif
    return false;
}

#ifdef __ANDROID__
// ---- the control panel (RecompActivity.controlPanel, ControlPanelView) ----
// As on iOS (platform_ui_ios.mm RecompControlPanel): the camera's four
// buttons over a 3D map and the commands the game's screen offers, in the
// game's frame (touch-ui/camera-panel/, layout.json), placed clear of the
// game's interface. Here the cells, their grid and their place are worked out
// (in dp, the panel's sizes being iOS's points); the view, the player's order
// of the commands and the folded state are the activity's. A press comes back
// on the activity's thread and waits for the host's next turn.
namespace {

struct PanelArt {
    bool ok = false;
    double frame_x = 0, frame_y = 0, rot_cx = 0, rot_cy = 0, rot_r = 0, zoom_r = 0;
};

struct PanelCommand {
    std::string id, label, brief, keys, kind, symbol;
};

struct PanelRect {
    double x = 0, y = 0, w = 0, h = 0;
};

PanelArt panel_art() {
    static PanelArt art;
    static bool looked = false;
    if (looked)
        return art;
    looked = true;
    const char *files = SDL_GetAndroidExternalStoragePath();
    if (!files)
        return art;
    std::ifstream in(std::string(files) + "/touch-ui/camera-panel/layout.json", std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    controls::Json doc;
    std::string error;
    if (text.empty() || !controls::json_parse(text, &doc, &error))
        return art;
    const controls::Json *sprites = doc.get("sprites");
    const controls::Json *frame = sprites ? sprites->get("frame") : nullptr;
    const controls::Json *rot = sprites ? sprites->get("btn-rotate-left") : nullptr;
    const controls::Json *zoom = sprites ? sprites->get("btn-zoom-in") : nullptr;
    const controls::Json *center = rot ? rot->get("center") : nullptr;
    if (!frame || !rot || !zoom || !center || center->a.size() != 2)
        return art;
    art.frame_x = frame->num("x", 0);
    art.frame_y = frame->num("y", 0);
    art.rot_cx = center->a[0].n;
    art.rot_cy = center->a[1].n;
    art.rot_r = rot->num("radius", 0);
    art.zoom_r = zoom->num("radius", 0);
    art.ok = art.zoom_r > 0;
    return art;
}

// The panel's measures in dp, as iOS's camera_button_pt, cell_pt and
// frame_margins_px have them: a phone's buttons 44 dp; a larger screen's the
// game's own round ones' (the document's "button"), else 64.
double g_large_button_dp = 64;
double button_dp(bool phone) {
    return phone ? 44 : g_large_button_dp;
}
void cell_dp(bool phone, double *w, double *h) {
    const double d = button_dp(phone), k = phone ? 1 : d / 64;
    *w = d + (phone ? 16 : 24 * k);
    *h = d + 3 + (phone ? 24 : 30 * k);
}
void panel_size(const PanelArt &art, bool phone, int cols, int rows, double *w, double *h) {
    const double s = button_dp(phone) / (2 * art.zoom_r);
    const double left = art.rot_cx - art.rot_r - art.frame_x, top = art.rot_cy - art.rot_r - art.frame_y;
    double cw, ch;
    cell_dp(phone, &cw, &ch);
    *w = cols * cw + 2 * left * s;
    *h = rows * ch + (2 * top + 40) * s;
}

// iOS's place_panel: a grid of `count` cells inside `safe`, clear of the
// game's interface (`busy`), nearest the top left (a phone's camera housing's
// side; on a larger screen where place_over_corner finds no room).
PanelRect place_panel(const PanelArt &art, bool phone, int count, const PanelRect &safe,
                 const std::vector<PanelRect> &busy, int *cols_out) {
    PanelRect best;
    double best_score = 1e300;
    *cols_out = std::max(count, 1);
    const double step = 6, gap = 4;
    for (int rows = 1; rows <= std::max(count, 1); ++rows) {
        const int cols = (std::max(count, 1) + rows - 1) / rows;
        if ((cols - 1) * rows >= count && rows > 1)
            continue;
        double w, h;
        panel_size(art, phone, cols, rows, &w, &h);
        if (w > safe.w || h > safe.h)
            continue;
        for (double y = safe.y; y + h <= safe.y + safe.h; y += step) {
            if (best_score < 1000 && y - safe.y > best_score)
                break;
            for (double i = 0; i + w <= safe.w; i += step) {
                const double x = safe.x + i;
                double over = 0;
                for (const PanelRect &b : busy) {
                    const double l = std::max(x, b.x - gap), r = std::min(x + w, b.x + b.w + gap);
                    const double t = std::max(y, b.y - gap), d = std::min(y + h, b.y + b.h + gap);
                    if (r > l && d > t)
                        over += (r - l) * (d - t);
                }
                const double score = over * 1000 + i + (y - safe.y) + rows * 0.5;
                if (score < best_score) {
                    best_score = score;
                    best = {x, y, w, h};
                    *cols_out = cols;
                }
                if (best_score < 1000 && i + (y - safe.y) > best_score)
                    break;
            }
        }
    }
    return best;
}

// iOS's place_over_corner, on a larger screen: at the left, right above what
// the game keeps in the picture's bottom-left corner (the map's minimap, a
// battle's hero portrait), a grid two buttons wide growing up from there, as
// far in from the edge as a battle's portrait stands. ok false where there is
// no such window or no grid fits above it.
PanelRect place_over_corner(const PanelArt &art, int count, const PanelRect &safe, const PanelRect &pic,
                            const std::vector<PanelRect> &busy, int *cols_out, bool *ok) {
    *ok = false;
    const PanelRect *anchor = nullptr;
    for (const PanelRect &r : busy) {
        if (r.x > pic.x + pic.w * 0.12 || r.y + r.h < pic.y + pic.h * 0.85)
            continue; // not in the corner
        if (!anchor || r.w * r.h > anchor->w * anchor->h)
            anchor = &r; // the corner's largest: the minimap, not its small buttons
    }
    if (!anchor)
        return {};
    const double gap = 4;
    const double x = std::max(std::max(safe.x, anchor->x), pic.x + pic.w * 0.02);
    const double bottom = std::min(anchor->y - gap, safe.y + safe.h);
    PanelRect best;
    double best_score = 1e300;
    const int n = std::max(count, 1);
    for (int cols = std::min(2, n); cols <= n; ++cols) {
        const int rows = (n + cols - 1) / cols;
        if (cols > 2 && (rows - 1) * cols >= n)
            continue; // the same rows as fewer columns give
        double w, h;
        panel_size(art, false, cols, rows, &w, &h);
        if (x + w > safe.x + safe.w || bottom - h < safe.y)
            continue;
        const PanelRect r{x, bottom - h, w, h};
        double over = 0;
        for (const PanelRect &b : busy) {
            if (b.w < pic.w * 0.04 || b.h < pic.h * 0.04)
                continue; // smaller than a button: a battle's stack counter, which moves
            const double l = std::max(r.x, b.x - gap), rr = std::min(r.x + r.w, b.x + b.w + gap);
            const double t = std::max(r.y, b.y - gap), d = std::min(r.y + r.h, b.y + b.h + gap);
            if (rr > l && d > t)
                over += (rr - l) * (d - t);
        }
        // Clear beats any overlap; then two columns, else the fewest more.
        const double score = over * 1000 + cols;
        if (score < best_score) {
            best_score = score;
            best = r;
            *cols_out = cols;
            *ok = true;
        }
    }
    return best;
}

void json_text(std::string &out, const std::string &s) {
    out += '"';
    for (const unsigned char c : s) {
        if (c == '"' || c == '\\')
            out += '\\', out += char(c);
        else if (c < 0x20) {
            char buf[8];
            snprintf(buf, sizeof buf, "\\u%04x", c);
            out += buf;
        } else
            out += char(c);
    }
    out += '"';
}

struct PanelState {
    std::string commands; // the document last parsed
    uint32_t generation = 0;
    std::string screen;
    std::vector<PanelCommand> all;
    std::vector<PanelRect> busy; // fractions of the picture
    double button_w = 0;         // the game's round button: a fraction of the picture's width
    std::string asked, sent, active;
    bool shown = false;
};
PanelState g_panel;

// Presses from the activity's thread, for the host's turn.
std::mutex g_panel_presses_m;
std::vector<std::pair<int, std::string>> g_panel_presses;

// This copy's queue (a game module has its own host): the activity is handed
// the function, as the native screens are.
void panel_press(int step, const char *id) {
    std::lock_guard<std::mutex> lock(g_panel_presses_m);
    g_panel_presses.emplace_back(step, id ? id : "");
}

void panel_call(const char *method, const char *sig, const std::string &arg, bool with_press = false) {
    static bool logged = false;
    JNIEnv *env = haptics_env();
    jclass cls = env ? haptics_activity_class(env) : nullptr;
    if (!cls)
        return;
    jmethodID m = env->GetStaticMethodID(cls, method, sig);
    if (jni_failed(env, "[panel] GetStaticMethodID failed", &logged) || !m)
        return;
    jstring s = env->NewStringUTF(arg.c_str());
    if (with_press)
        env->CallStaticVoidMethod(cls, m, s, jlong(reinterpret_cast<intptr_t>(&panel_press)));
    else
        env->CallStaticVoidMethod(cls, m, s);
    env->DeleteLocalRef(s);
    jni_failed(env, "[panel] call failed", &logged);
}

} // namespace

// A press on the panel (ControlPanelView): `step` a RECOMP_CAMERA_* step, or
// 0 and the command's id, to the queue of the host that showed the panel
// (`fn`, its panel_press: the app's or a game module's).
extern "C" JNIEXPORT void JNICALL Java_dev_recompkit_RecompActivity_nativePanelPress(JNIEnv *env, jclass,
                                                                                     jlong fn, jint step,
                                                                                     jstring id) {
    auto press = reinterpret_cast<void (*)(int, const char *)>(static_cast<intptr_t>(fn));
    if (!press)
        return;
    std::string text;
    if (id) {
        const char *c = env->GetStringUTFChars(id, nullptr);
        text = c ? c : "";
        if (c)
            env->ReleaseStringUTFChars(id, c);
    }
    press(int(step), text.c_str());
}
#endif

void platform_ui_control_panel(SDL_Window *window, const ControlPanel &want, void (*camera)(int),
                               void (*command)(const char *)) {
#ifdef __ANDROID__
    PanelState &st = g_panel;
    {
        std::vector<std::pair<int, std::string>> presses;
        {
            std::lock_guard<std::mutex> lock(g_panel_presses_m);
            presses.swap(g_panel_presses);
        }
        for (const auto &p : presses)
            if (p.first && camera)
                camera(p.first);
            else if (!p.first && command)
                command(p.second.c_str());
    }
    const PanelArt art = panel_art();
    const char *commands_now = want.commands ? want.commands : "";
    if (want.generation != st.generation || st.commands != commands_now) {
        st.commands = commands_now;
        st.generation = want.generation;
        st.asked.clear();
        st.all.clear();
        st.busy.clear();
        st.screen.clear();
        controls::Json doc;
        std::string error;
        if (!st.commands.empty() && controls::json_parse(st.commands, &doc, &error)) {
            st.screen = doc.str("screen", "");
            // The game's round button keeps its size while its dial is away
            // (a dialog over the map): the last one seen stays.
            if (const controls::Json *b = doc.get("button"); b && b->a.size() == 2 && b->a[0].n > 0)
                st.button_w = b->a[0].n;
            if (const controls::Json *busy = doc.get("busy"))
                for (const controls::Json &r : busy->a)
                    if (r.a.size() == 4)
                        st.busy.push_back({r.a[0].n, r.a[1].n, r.a[2].n - r.a[0].n, r.a[3].n - r.a[1].n});
            if (const controls::Json *list = doc.get("commands"))
                for (const controls::Json &c : list->a) {
                    PanelCommand pc;
                    pc.id = c.str("id", "");
                    if (pc.id.empty())
                        continue;
                    pc.label = c.str("label", pc.id.c_str());
                    pc.brief = c.str("short", "");
                    pc.keys = c.str("keys", "");
                    pc.kind = c.str("kind", "tap");
                    pc.symbol = c.str("symbol", "");
                    st.all.push_back(pc);
                }
        }
    }
    // Window pixels to dp (iOS's points).
    float density = window ? SDL_GetWindowDisplayScale(window) : 1.0f;
    if (!(density >= 1.0f))
        density = 1.0f;
    int ww = 0, wh = 0;
    if (window)
        SDL_GetWindowSize(window, &ww, &wh);
    SDL_Rect safe_px{0, 0, ww, wh};
    if (window)
        SDL_GetWindowSafeArea(window, &safe_px);
    const PanelRect safe{safe_px.x / density + 6, safe_px.y / density + 6, safe_px.w / density - 12,
                    safe_px.h / density - 12};
    const PanelRect pic = want.pic_w > 0 ? PanelRect{want.pic_x / density, want.pic_y / density, want.pic_w / density,
                                           want.pic_h / density}
                                    : PanelRect{0, 0, ww / density, wh / density};
    char asked[160];
    snprintf(asked, sizeof asked, "%d%d %.1f,%.1f,%.1f,%.1f %.1f,%.1f,%.1f,%.1f", want.phone ? 1 : 0,
             want.camera ? 1 : 0, safe.x, safe.y, safe.w, safe.h, pic.x, pic.y, pic.w, pic.h);
    const bool visible = art.ok && (want.camera || !st.all.empty());
    if (st.asked != asked) {
        st.asked = asked;
        std::string doc = "{";
        if (visible) {
            std::vector<PanelRect> busy;
            for (const PanelRect &f : st.busy)
                busy.push_back({pic.x + f.x * pic.w, pic.y + f.y * pic.h, f.w * pic.w, f.h * pic.h});
            const int cells = (want.camera ? 4 : 0) + int(st.all.size());
            // On a larger screen the game's interface is its own (not the
            // phone's rows): the panel's buttons as large as its round ones.
            if (!want.phone)
                g_large_button_dp = st.button_w > 0 ? std::min(72.0, std::max(40.0, st.button_w * pic.w)) : 64;
            int cols = 1;
            bool corner = false;
            PanelRect place;
            if (!want.phone)
                place = place_over_corner(art, cells, safe, pic, busy, &cols, &corner);
            if (!corner)
                place = place_panel(art, want.phone, cells, safe, busy, &cols);
            char head[240];
            snprintf(head, sizeof head,
                     "\"phone\":%s,\"camera\":%s,\"cols\":%d,\"x\":%.1f,\"y\":%.1f,\"button\":%.1f,\"screen\":",
                     want.phone ? "true" : "false", want.camera ? "true" : "false", cols, place.x, place.y,
                     button_dp(want.phone));
            doc += head;
            json_text(doc, st.screen);
            doc += ",\"commands\":[";
            for (size_t i = 0; i < st.all.size(); ++i) {
                const PanelCommand &c = st.all[i];
                doc += i ? ",{\"id\":" : "{\"id\":";
                json_text(doc, c.id);
                doc += ",\"label\":";
                json_text(doc, c.label);
                doc += ",\"short\":";
                json_text(doc, c.brief);
                doc += ",\"keys\":";
                json_text(doc, c.keys);
                doc += ",\"symbol\":";
                json_text(doc, c.symbol);
                doc += "}";
            }
            doc += "]";
            static const bool trace = getenv("RECOMP_TRACE_HOTKEYS") != nullptr;
            if (trace)
                fprintf(stderr, "[panel] placed: %d cells, %d columns at %.0f,%.0f dp, buttons %.0f dp, %zu busy\n",
                        cells, cols, place.x, place.y, button_dp(want.phone), busy.size());
        }
        doc += "}";
        // The same cells in the same place (another picture of the same
        // screen): the view stays.
        if (doc != st.sent) {
            st.sent = doc;
            panel_call("controlPanel", "(Ljava/lang/String;J)V", visible ? doc : std::string(), true);
            st.active.clear();
        }
    }
    const std::string active = want.active ? want.active : "";
    if (visible && active != st.active) {
        st.active = active;
        panel_call("controlPanelActive", "(Ljava/lang/String;)V", active);
    }
#else
    (void)window, (void)want, (void)camera, (void)command;
#endif
}
void platform_ui_split_ring(SDL_Window *, bool visible, double x, double y, double progress) {
#ifdef __ANDROID__
    // RecompActivity.splitRing draws it (SplitRingView), as RecompSplitRing
    // does on iOS; asked every turn, so told only what changed.
    static bool shown = false;
    static double last_x = -1, last_y = -1, last_p = -1;
    if (!visible && !shown)
        return;
    if (visible && shown && std::abs(x - last_x) < 0.5 && std::abs(y - last_y) < 0.5 &&
        std::abs(progress - last_p) < 0.01)
        return;
    shown = visible;
    last_x = x, last_y = y, last_p = progress;
    static bool logged_method = false, logged_call = false;
    JNIEnv *env = haptics_env();
    jclass cls = env ? haptics_activity_class(env) : nullptr;
    if (!cls)
        return;
    jmethodID m = env->GetStaticMethodID(cls, "splitRing", "(ZFFF)V");
    if (jni_failed(env, "[split] GetStaticMethodID(splitRing) failed", &logged_method) || !m)
        return;
    env->CallStaticVoidMethod(cls, m, jboolean(visible), jfloat(x), jfloat(y), jfloat(progress));
    jni_failed(env, "[split] CallStaticVoidMethod(splitRing) failed", &logged_call);
#else
    (void)visible, (void)x, (void)y, (void)progress;
#endif
}
void platform_ui_hand_over_lifecycle() {}
void platform_ui_window_closing(SDL_Window *) {}

#if !defined(__APPLE__) // the Mac's: sdl/native_screen_mac.mm
void platform_ui_native_screen(SDL_Window *, const char *state, void (*command)(const char *)) {
#ifdef __ANDROID__
    // The game's screens drawn natively (native-screens/android in the game's
    // repository, Jetpack Compose) through RecompActivity.nativeScreen: the
    // document, or none to hide them. Commands come back through
    // nativeScreenCommand with the function handed over here, which is this
    // module's (an expansion's game module, not libmain, runs its game).
    static bool logged_method = false, logged_call = false;
    JNIEnv *env = haptics_env();
    jclass cls = env ? haptics_activity_class(env) : nullptr;
    if (!cls)
        return;
    jmethodID m = env->GetStaticMethodID(cls, "nativeScreen", "(Ljava/lang/String;J)V");
    if (jni_failed(env, "[screens] GetStaticMethodID(nativeScreen) failed", &logged_method) || !m)
        return;
    jstring doc = state ? env->NewStringUTF(state) : nullptr;
    env->CallStaticVoidMethod(cls, m, doc, jlong(reinterpret_cast<intptr_t>(command)));
    if (doc)
        env->DeleteLocalRef(doc);
    jni_failed(env, "[screens] CallStaticVoidMethod(nativeScreen) failed", &logged_call);
#else
    (void)state, (void)command;
#endif
}

#ifdef __ANDROID__
// A native screen's command ({"do": ...}) to the game, through the function
// platform_ui_native_screen handed over (RecompActivity.screenCommand).
extern "C" JNIEXPORT void JNICALL Java_dev_recompkit_RecompActivity_nativeScreenCommand(JNIEnv *env, jclass,
                                                                                        jlong fn, jstring json) {
    auto command = reinterpret_cast<void (*)(const char *)>(intptr_t(fn));
    if (!command || !json)
        return;
    const char *c = env->GetStringUTFChars(json, nullptr);
    if (c) {
        command(c);
        env->ReleaseStringUTFChars(json, c);
    }
}
#endif
#endif

#if defined(__APPLE__)
namespace {
bool same_bytes(const std::filesystem::path &a, const std::filesystem::path &b) {
    std::ifstream fa(a, std::ios::binary), fb(b, std::ios::binary);
    if (!fa || !fb)
        return false;
    char ba[65536], bb[65536];
    while (fa && fb) {
        fa.read(ba, sizeof ba);
        fb.read(bb, sizeof bb);
        if (fa.gcount() != fb.gcount() || memcmp(ba, bb, (size_t)fa.gcount()) != 0)
            return false;
    }
    return fa.eof() && fb.eof();
}
} // namespace

// macOS: game.toml [macos] profile_files, the same copy as on iOS without its
// phone/ files (an iPhone's only); a file is copied again when its bytes differ.
void platform_ui_seed_profile(const std::string &profile_dir) {
    namespace fs = std::filesystem;
    const std::string seed = host_resource("profile-seed");
    std::error_code ec;
    if (seed.empty() || profile_dir.empty() || !fs::is_directory(seed, ec))
        return;
    for (auto it = fs::recursive_directory_iterator(seed, ec);
         !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (!it->is_regular_file(ec))
            continue;
        const fs::path rel = fs::relative(it->path(), seed, ec);
        if (rel.begin() != rel.end() && *rel.begin() == "phone")
            continue;
        const fs::path dest = fs::path(profile_dir) / rel;
        std::error_code e2;
        if (fs::exists(dest, e2) && fs::file_size(dest, e2) == it->file_size(e2) &&
            same_bytes(it->path(), dest))
            continue; // a rebuilt mod can keep its size: the bytes decide
        fs::create_directories(dest.parent_path(), e2);
        fs::copy_file(it->path(), dest, fs::copy_options::overwrite_existing, e2);
        fprintf(stderr, "[macos] profile file %s: %s\n", rel.c_str(),
                e2 ? e2.message().c_str() : "put in place");
    }
}
#else
void platform_ui_seed_profile(const std::string &) {}
#endif

#ifdef __ANDROID__
namespace {
// A phone-class device (RecompActivity.phoneDevice: one of its screens is
// narrower than 600 points, a foldable's closed one too), handed over as
// RECOMP_ANDROID_PHONE before SDL_main.
bool android_phone_device() {
    const char *v = getenv("RECOMP_ANDROID_PHONE");
    return v && strcmp(v, "1") == 0;
}
} // namespace
#endif

bool platform_ui_phone_interface() {
#ifdef __ANDROID__
    // host.ui/phone_interface, as on iOS: 0 off, 1 by the device (a
    // phone's, a foldable's both screens), 2 always (a tablet too).
    if (!platform_ui_touch_device())
        return false;
    int64_t on = 1;
    mods_settings_file_get("host.ui/phone_interface", &on);
    const bool phone = on == 2 || (on != 0 && android_phone_device());
    static int told = -1;
    if (told != int(phone)) {
        told = int(phone);
        fprintf(stderr, "[host] phone interface %s (a phone-class device: %s, setting %d)\n",
                phone ? "on" : "off", android_phone_device() ? "yes" : "no", int(on));
    }
    return phone;
#else
    return false;
#endif
}

bool platform_ui_keypad_wanted() {
#ifdef __ANDROID__
    return !SDL_HasKeyboard();
#else
    return false;
#endif
}

bool platform_ui_touch_device() {
#ifdef __ANDROID__
    return !android_desktop();
#else
    return false;
#endif
}

bool platform_ui_phone() {
#ifdef __ANDROID__
    // A phone-class device, as an iPhone is one: the window's size then says
    // which form it plays in (host/sdl/main.cpp note_phone_form), as on a
    // foldable iPhone.
    return platform_ui_touch_device() && android_phone_device();
#else
    return false;
#endif
}

int platform_ui_cutout_side() {
#ifdef __ANDROID__
    // The side the system keeps clear the most of (its camera cutout): -1
    // left, 1 right, 0 neither.
    int n = 0;
    SDL_Window **windows = SDL_GetWindows(&n);
    SDL_Window *w = windows && n > 0 ? windows[0] : nullptr;
    SDL_free(windows);
    int ww = 0, wh = 0;
    SDL_Rect safe{};
    if (!w || !SDL_GetWindowSafeArea(w, &safe) || !SDL_GetWindowSize(w, &ww, &wh) || ww <= wh)
        return 0;
    const int left = safe.x, right = ww - safe.x - safe.w;
    return left > right + 4 ? -1 : right > left + 4 ? 1 : 0;
#else
    return 0;
#endif
}

bool platform_ui_cutout_in_corner(int w_pt, int h_pt) {
#ifdef __ANDROID__
    // By the screen's shape, as iOS guesses without its occluded regions: a
    // long phone's camera sits in the middle of a side, a shorter screen's
    // (a foldable's) in a corner.
    const int lo = std::min(w_pt, h_pt), hi = std::max(w_pt, h_pt);
    return lo > 0 && hi < 1.8 * lo;
#else
    (void)w_pt;
    (void)h_pt;
    return false;
#endif
}

bool platform_ui_pointer_capture_supported() {
#ifdef __ANDROID__
    return false;
#else
    return true;
#endif
}

int platform_ui_default_overlay() {
#ifdef __ANDROID__
    return 0;
#else
    return 2;
#endif
}

void platform_ui_process_exit(int code) {
#ifdef __ANDROID__
    // main has called SDL_Quit and destroyed its window. End the process:
    // minimizing here would leave a dead game in the activity's task.
    SDL_Log("[android] the game exited (%d); ending the app", code);
    exit(code);
#else
    (void)code;
    // main() returns; the process ends the ordinary way.
#endif
}

void platform_ui_haptic_tap() {
#ifdef __ANDROID__
    static bool logged_method = false, logged_call = false;
    JNIEnv *env = haptics_env();
    jclass cls = env ? haptics_activity_class(env) : nullptr;
    if (!cls)
        return;
    jmethodID m = env->GetStaticMethodID(cls, "hapticTap", "()V");
    if (jni_failed(env, "[haptics] GetStaticMethodID(hapticTap) failed", &logged_method) || !m)
        return;
    env->CallStaticVoidMethod(cls, m);
    jni_failed(env, "[haptics] CallStaticVoidMethod(hapticTap) failed", &logged_call);
#endif
    // Desktop: no-op.
}

void platform_ui_device_rumble(uint16_t low, uint16_t high) {
#ifdef __ANDROID__
    static bool logged_method = false, logged_call = false;
    JNIEnv *env = haptics_env();
    jclass cls = env ? haptics_activity_class(env) : nullptr;
    if (!cls)
        return;
    jmethodID m = env->GetStaticMethodID(cls, "deviceRumble", "(II)V");
    if (jni_failed(env, "[haptics] GetStaticMethodID(deviceRumble) failed", &logged_method) || !m)
        return;
    env->CallStaticVoidMethod(cls, m, jint(low), jint(high));
    jni_failed(env, "[haptics] CallStaticVoidMethod(deviceRumble) failed", &logged_call);
#else
    (void)low;
    (void)high;
    // Desktop: no-op.
#endif
}
