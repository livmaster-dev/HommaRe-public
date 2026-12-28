// android_files.cpp - see android_files.h.
#include "android_files.h"

#include "../../../platform/os.h"
#include "../launcher.h"
#include "../launcher_sdl.h"
#include "detect.h"
#include "l10n.h"
#include "../../../third_party/miniz/miniz.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <jni.h>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>

namespace launcher::native::android {

namespace {

std::string join(const std::string &a, const std::string &b) {
    return a.empty() || a.back() == '/' ? a + b : a + "/" + b;
}

void make_dirs(const std::string &dir) {
    for (size_t i = dir.find('/', 1); i != std::string::npos; i = dir.find('/', i + 1))
        os_mkdir(dir.substr(0, i).c_str());
    os_mkdir(dir.c_str());
}

void remove_tree(const std::string &path) {
    OsStat st{};
    if (os_lstat(path.c_str(), &st) != 0)
        return;
    if (st.is_dir) {
        std::vector<std::string> names;
        os_listdir(
            path.c_str(),
            [](const char *name, void *user) {
                static_cast<std::vector<std::string> *>(user)->push_back(name);
                return 0;
            },
            &names);
        for (const std::string &n : names)
            if (n != "." && n != "..")
                remove_tree(join(path, n));
        rmdir(path.c_str());
    } else {
        os_unlink(path.c_str());
    }
}

// A name the picker showed, safe as one path component.
std::string component(std::string name) {
    for (char &c : name)
        if (c == '/' || c == '\0')
            c = '_';
    return name.empty() || name == "." || name == ".." ? "picked" : name;
}

// A picked folder's name from its tree URI's document id ("primary:Download/x").
std::string tree_name(const ::launcher::Picked &p) {
    std::string name = p.name;
    for (const char sep : {'/', ':'}) {
        const size_t at = name.find_last_of(sep);
        if (at != std::string::npos)
            name = name.substr(at + 1);
    }
    std::string decoded;
    for (size_t i = 0; i < name.size(); ++i) {
        if (name[i] == '%' && i + 2 < name.size()) {
            decoded.push_back(char(strtol(name.substr(i + 1, 2).c_str(), nullptr, 16)));
            i += 2;
        } else {
            decoded.push_back(name[i]);
        }
    }
    return component(decoded);
}

// The documents linked by the last pick stay open while the app runs: the
// links name them through these descriptors.
std::mutex g_open_lock;
std::vector<int> g_open;

void keep_open(int fd) {
    std::lock_guard<std::mutex> lock(g_open_lock);
    g_open.push_back(fd);
}

void close_kept() {
    std::lock_guard<std::mutex> lock(g_open_lock);
    for (int fd : g_open)
        close(fd);
    g_open.clear();
}

// Where the links go: the app's internal storage, which holds symbolic
// links (its external files folder does not), emptied on each pick.
std::string staging_dir() {
    const char *internal = SDL_GetAndroidInternalStoragePath();
    return internal ? join(internal, "picked") : "/nonexistent";
}

struct Doc {
    std::string uri, relative;
    uint64_t size = 0;
};

// Copies `fd` (from its start) into `path`, adding to the progress as it goes;
// `last` is when the progress was last reported (shared by the files of one
// import, so a run of small files is reported too).
Outcome copy_fd(int fd, const std::string &path, Progress &p, const ProgressFn &progress, uint64_t &last) {
    const int out = os_fd_open(path.c_str(), OS_O_WRONLY | OS_O_CREAT | OS_O_TRUNC);
    if (out < 0)
        return Outcome::fail(t("importFailed", {{"reason", path + ": " + strerror(errno)}}));
    lseek(fd, 0, SEEK_SET);
    std::vector<uint8_t> buf(1 << 20);
    for (;;) {
        const ssize_t n = read(fd, buf.data(), buf.size());
        if (n < 0 && errno == EINTR)
            continue;
        if (n <= 0) {
            os_fd_close(out);
            if (n < 0) {
                os_unlink(path.c_str());
                return Outcome::fail(t("importFailed", {{"reason", strerror(errno)}}));
            }
            return {};
        }
        for (ssize_t off = 0; off < n;) {
            const int64_t w = os_fd_write(out, buf.data() + off, size_t(n - off));
            if (w <= 0) {
                const std::string why = strerror(errno);
                os_fd_close(out);
                os_unlink(path.c_str());
                return Outcome::fail(t("importFailed", {{"reason", why}}));
            }
            off += w;
        }
        p.bytes_done += n;
        if (SDL_GetTicks() - last > 200) {
            last = SDL_GetTicks();
            if (!progress(p)) {
                os_fd_close(out);
                os_unlink(path.c_str());
                return Outcome::cancel();
            }
        }
    }
}

// The installers' documents under `dir`, each by its own name: a link to its
// descriptor when this process can open the document again through it (the
// system then lets innoextract, a child that inherits the descriptor, read
// it in place), else a copy.
Outcome link_documents(const std::vector<Doc> &docs, const std::string &dir, Progress &p,
                       const ProgressFn &progress) {
    // The links of an earlier pick name descriptors closed here: all go.
    close_kept();
    remove_tree(staging_dir());
    make_dirs(dir);
    p.phase = Progress::Copying;
    p.files_total = int(docs.size());
    p.bytes_total = 0;
    for (const Doc &d : docs)
        p.bytes_total += int64_t(d.size);
    uint64_t last = 0;
    for (const Doc &d : docs) {
        p.current = d.relative;
        if (!progress(p))
            return Outcome::cancel();
        const std::string at = join(dir, d.relative);
        make_dirs(parent_dir(at));
        const int opened = ::launcher::android_open_document(d.uri);
        // A duplicate is not closed on exec: innoextract inherits it.
        const int fd = opened >= 0 ? dup(opened) : -1;
        if (opened >= 0)
            close(opened);
        if (fd < 0)
            return Outcome::fail(t("importFailed", {{"reason", d.relative + ": " + strerror(errno)}}));
        // The launcher only looks at the link (its name, its size through
        // stat); innoextract reads through the descriptor it names
        // (android-patches/ in third_party/innoextract), since opening a
        // document again by name is what Android refuses (a file in
        // Downloads that another app made).
        const std::string target = "/proc/self/fd/" + std::to_string(fd);
        bool linked = false;
        if (symlink(target.c_str(), at.c_str()) == 0) {
            struct stat st{};
            if (stat(at.c_str(), &st) == 0 && S_ISREG(st.st_mode)) {
                linked = true;
            } else {
                fprintf(stderr, "[launcher] %s cannot be looked at through its link (%s): copying it\n",
                        d.relative.c_str(), strerror(errno));
                os_unlink(at.c_str());
            }
        }
        if (linked) {
            keep_open(fd);
            p.bytes_done += int64_t(d.size);
        } else {
            const Outcome o = copy_fd(fd, at, p, progress, last);
            close(fd);
            if (!o.ok)
                return o;
        }
        p.files_done += 1;
    }
    progress(p);
    return {};
}

bool installer_name(const std::string &name) {
    std::string base;
    int index = 0;
    return finder::is_setup_name(name) || finder::is_patch_name(name) || finder::slice(name, &base, &index);
}

// A picked folder: the installers in it, linked; or, when it holds none, the
// game in it copied into the Games folder.
Outcome materialize_tree(const ::launcher::Picked &picked, const std::string &games_dir,
                         const std::vector<std::string> &exclude, const ProgressFn &progress,
                         std::vector<std::string> *paths) {
    Progress p;
    p.name = tree_name(picked);
    p.phase = Progress::Copying;
    progress(p);
    std::vector<::launcher::Entry> entries;
    std::vector<std::string> documents;
    std::string error;
    if (!::launcher::android_list_tree(picked.uri, &entries, &documents, &error))
        return Outcome::fail(t("importFailed", {{"reason", error}}));
    std::vector<Doc> installers;
    for (const ::launcher::Entry &e : entries)
        if (!e.is_dir && installer_name(file_name(e.relative)))
            installers.push_back({documents[e.index], e.relative, e.size});
    if (!installers.empty()) {
        const std::string dir = join(staging_dir(), p.name);
        const Outcome o = link_documents(installers, dir, p, progress);
        if (o.ok)
            paths->push_back(dir);
        return o;
    }
    // An installed game, copied whole but for what the app never reads.
    const std::string dest = join(games_dir, p.name);
    std::vector<const ::launcher::Entry *> files;
    p.bytes_total = 0;
    for (const ::launcher::Entry &e : entries)
        if (!e.is_dir && !::launcher::excluded(e.relative, exclude)) {
            files.push_back(&e);
            p.bytes_total += int64_t(e.size);
        }
    p.files_total = int(files.size());
    uint64_t last = 0;
    for (const ::launcher::Entry *e : files) {
        const std::string at = join(dest, e->relative);
        p.current = e->relative;
        if (SDL_GetTicks() - last > 200) {
            last = SDL_GetTicks();
            if (!progress(p))
                return Outcome::cancel();
        }
        // A file already copied whole (an import that was cancelled) stays.
        OsStat st{};
        if (os_stat(at.c_str(), &st) == 0 && st.is_regular && uint64_t(st.size) == e->size) {
            p.bytes_done += int64_t(e->size);
            p.files_done += 1;
            continue;
        }
        make_dirs(parent_dir(at));
        const int fd = ::launcher::android_open_document(documents[e->index]);
        if (fd < 0)
            return Outcome::fail(t("importFailed", {{"reason", e->relative}}));
        const Outcome o = copy_fd(fd, at + ".part", p, progress, last);
        close(fd);
        if (!o.ok)
            return o;
        if (rename((at + ".part").c_str(), at.c_str()) != 0)
            return Outcome::fail(t("importFailed", {{"reason", at + ": " + strerror(errno)}}));
        p.files_done += 1;
    }
    progress(p);
    paths->push_back(dest);
    return {};
}

} // namespace

void forget_picked() {
    close_kept();
    remove_tree(staging_dir());
}

namespace {

bool save_file(const std::string &name) {
    const size_t dot = name.find_last_of('.');
    if (dot == std::string::npos)
        return false;
    std::string ext = name.substr(dot);
    for (char &c : ext)
        c = char(tolower((unsigned char)c));
    return ext == ".sav" || ext == ".cfg";
}

// A save's path inside the app's files: under profile/ or profiles/, no
// part empty, "." or "..".
bool save_path(const std::string &rel) {
    if (rel.rfind("profile/", 0) != 0 && rel.rfind("profiles/", 0) != 0)
        return false;
    size_t start = 0;
    while (start <= rel.size()) {
        const size_t end = std::min(rel.find('/', start), rel.size());
        const std::string part = rel.substr(start, end - start);
        if (part.empty() || part == "." || part == ".." || part.find('\\') != std::string::npos)
            return false;
        start = end + 1;
    }
    return save_file(rel);
}

void list_saves(const std::string &root, const std::string &rel, std::vector<std::string> *out) {
    std::vector<std::string> names;
    std::pair<std::vector<std::string> *, int> ctx(&names, 0);
    os_listdir(
        join(root, rel).c_str(),
        [](const char *name, void *p) {
            static_cast<std::pair<std::vector<std::string> *, int> *>(p)->first->push_back(name);
            return 0;
        },
        &ctx);
    for (const std::string &n : names) {
        const std::string child = rel.empty() ? n : rel + "/" + n;
        OsStat st{};
        if (os_stat(join(root, child).c_str(), &st) != 0)
            continue;
        if (st.is_dir)
            list_saves(root, child, out);
        else if (save_file(n))
            out->push_back(child);
    }
}

} // namespace

int export_saves(const std::string &zip_path, std::string *error) {
    const std::string root = data_dir();
    std::vector<std::string> files;
    for (const char *top : {"profile", "profiles"}) {
        OsStat st{};
        if (os_stat(join(root, top).c_str(), &st) == 0 && st.is_dir)
            list_saves(root, top, &files);
    }
    if (files.empty()) {
        *error = t("noSaves");
        return -1;
    }
    mz_zip_archive zip{};
    if (!mz_zip_writer_init_file(&zip, zip_path.c_str(), 0)) {
        *error = "cannot create " + zip_path;
        return -1;
    }
    // A file it cannot read (another app's, after a copy from elsewhere) is
    // left out, not the export.
    int added = 0;
    for (const std::string &rel : files) {
        if (mz_zip_writer_add_file(&zip, rel.c_str(), join(root, rel).c_str(), nullptr, 0, MZ_BEST_SPEED))
            ++added;
        else
            fprintf(stderr, "[launcher] saves export: %s cannot be read, left out\n", rel.c_str());
    }
    const bool ok = mz_zip_writer_finalize_archive(&zip) && added > 0;
    mz_zip_writer_end(&zip);
    if (!ok) {
        os_unlink(zip_path.c_str());
        *error = added ? "cannot finish " + zip_path : "the saves cannot be read";
        return -1;
    }
    return added;
}

int import_saves(const std::string &zip_path, std::string *kept, std::string *error) {
    kept->clear();
    mz_zip_archive zip{};
    if (!mz_zip_reader_init_file(&zip, zip_path.c_str(), 0)) {
        *error = t("notSavesZip");
        return -1;
    }
    const std::string root = data_dir();
    char when[32];
    const time_t now = time(nullptr);
    struct tm tm{};
    localtime_r(&now, &tm);
    strftime(when, sizeof when, "%Y-%m-%d %H%M%S", &tm);
    const std::string backup = join(join(root, "Saves replaced"), when);
    int count = 0, skipped = 0;
    const mz_uint n = mz_zip_reader_get_num_files(&zip);
    for (mz_uint i = 0; i < n; ++i) {
        mz_zip_archive_file_stat st{};
        if (!mz_zip_reader_file_stat(&zip, i, &st) || st.m_is_directory)
            continue;
        const std::string rel = st.m_filename;
        if (!save_path(rel)) {
            ++skipped;
            continue;
        }
        const std::string target = join(root, rel);
        OsStat have{};
        if (os_stat(target.c_str(), &have) == 0 && !have.is_dir) {
            const std::string aside = join(backup, rel);
            make_dirs(aside.substr(0, aside.find_last_of('/')));
            if (os_rename(target.c_str(), aside.c_str()) != 0) {
                *error = "cannot keep " + rel;
                mz_zip_reader_end(&zip);
                return -1;
            }
            *kept = backup;
        }
        make_dirs(target.substr(0, target.find_last_of('/')));
        if (!mz_zip_reader_extract_to_file(&zip, i, target.c_str(), 0)) {
            *error = "cannot write " + rel;
            mz_zip_reader_end(&zip);
            return -1;
        }
        ++count;
    }
    mz_zip_reader_end(&zip);
    if (count == 0) {
        *error = t("notSavesZip");
        return -1;
    }
    if (skipped)
        fprintf(stderr, "[launcher] saves import: %d entries that are not saves left out\n", skipped);
    return count;
}

void share_logs() {
    auto *e = static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv());
    jclass c = e ? e->FindClass("dev/recompkit/RecompActivity") : nullptr;
    jmethodID m = c ? e->GetStaticMethodID(c, "shareLogs", "()V") : nullptr;
    if (m)
        e->CallStaticVoidMethod(c, m);
    if (e && e->ExceptionCheck()) {
        e->ExceptionDescribe();
        e->ExceptionClear();
    }
    if (c)
        e->DeleteLocalRef(c);
}

namespace {

// For what is asked at every frame: resolved once, on SDL's main thread
// (where the launcher draws), as FindClass sees the app's own classes there.
jclass drawing_activity(JNIEnv *e) {
    static const jclass c = [e] {
        jclass local = e->FindClass("dev/recompkit/RecompActivity");
        jclass global = local ? static_cast<jclass>(e->NewGlobalRef(local)) : nullptr;
        if (local)
            e->DeleteLocalRef(local);
        return global;
    }();
    return c;
}

bool threw(JNIEnv *e) {
    if (!e->ExceptionCheck())
        return false;
    e->ExceptionDescribe();
    e->ExceptionClear();
    return true;
}

} // namespace

bool system_insets(int out[4]) {
    auto *e = static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv());
    const jclass c = e ? drawing_activity(e) : nullptr;
    static const jmethodID m = c ? e->GetStaticMethodID(c, "launcherInsets", "()[I") : nullptr;
    auto four = m ? static_cast<jintArray>(e->CallStaticObjectMethod(c, m)) : nullptr;
    if (!e || threw(e) || !four)
        return false;
    jint v[4] = {};
    e->GetIntArrayRegion(four, 0, 4, v);
    e->DeleteLocalRef(four);
    std::copy(v, v + 4, out);
    return !threw(e);
}

bool system_glyph(uint32_t cp, float size, bool bold, SystemGlyph *out) {
    auto *e = static_cast<JNIEnv *>(SDL_GetAndroidJNIEnv());
    const jclass c = e ? drawing_activity(e) : nullptr;
    static const jmethodID m = c ? e->GetStaticMethodID(c, "launcherGlyph", "(IFZ)[B") : nullptr;
    auto bytes = m ? static_cast<jbyteArray>(
                         e->CallStaticObjectMethod(c, m, jint(cp), jfloat(size), jboolean(bold)))
                   : nullptr;
    if (!e || threw(e) || !bytes)
        return false;
    int32_t box[4] = {};
    constexpr jsize kHead = sizeof(float) + sizeof box;
    const jsize n = e->GetArrayLength(bytes);
    bool ok = n >= kHead;
    if (ok) {
        e->GetByteArrayRegion(bytes, 0, sizeof(float), reinterpret_cast<jbyte *>(&out->advance));
        e->GetByteArrayRegion(bytes, sizeof(float), sizeof box, reinterpret_cast<jbyte *>(box));
        out->x = box[0];
        out->y = box[1];
        out->w = box[2];
        out->h = box[3];
        out->px.resize(size_t(n - kHead));
        ok = out->px.size() == size_t(out->w) * size_t(out->h);
        if (ok && n > kHead)
            e->GetByteArrayRegion(bytes, kHead, n - kHead,
                                  reinterpret_cast<jbyte *>(out->px.data()));
    }
    e->DeleteLocalRef(bytes);
    return ok;
}

std::string data_dir() {
    const char *external = SDL_GetAndroidExternalStoragePath();
    return external ? external : "";
}

void pick(bool folder, const std::string &games_dir, const std::vector<std::string> &exclude,
          std::function<void(Materialize)> done) {
    if (folder) {
        ::launcher::android_pick_tree([=](std::vector<::launcher::Picked> picked, std::string) {
            if (picked.empty())
                return;
            const ::launcher::Picked tree = picked.front();
            done([=](const ProgressFn &progress, std::vector<std::string> *paths) {
                return materialize_tree(tree, games_dir, exclude, progress, paths);
            });
        });
        return;
    }
    ::launcher::android_pick_documents([=](std::vector<::launcher::Picked> picked, std::string) {
        if (picked.empty())
            return;
        std::vector<Doc> docs;
        for (const ::launcher::Picked &p : picked)
            docs.push_back({p.uri, component(p.name), 0});
        done([=](const ProgressFn &progress, std::vector<std::string> *paths) {
            Progress p;
            p.name = docs.front().relative;
            std::vector<Doc> sized = docs;
            // The sizes, for the progress of a copy (a link costs nothing).
            for (Doc &d : sized) {
                const int fd = ::launcher::android_open_document(d.uri);
                struct stat st{};
                if (fd >= 0 && fstat(fd, &st) == 0)
                    d.size = uint64_t(st.st_size);
                if (fd >= 0)
                    close(fd);
            }
            const std::string dir = join(staging_dir(), "installers");
            const Outcome o = link_documents(sized, dir, p, progress);
            if (o.ok)
                for (const Doc &d : sized)
                    paths->push_back(join(dir, d.relative));
            return o;
        });
    });
}

} // namespace launcher::native::android
