// gog.cpp - see gog.h. A port of apple/LauncherGog.swift: the same requests,
// the same plan and the same checks, so that both launchers download the
// same files and read each other's unfinished installs.
#include "gog.h"

#include "../../../platform/os.h"
#include "../../../runtime/sha256.h"
#include "../../../third_party/miniz/miniz.h"
#include "../../controls/json.h"
#include "../launcher.h"
#include "detect.h"
#include "l10n.h"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <deque>
#include <filesystem>
#include <future>
#include <map>
#include <mutex>
#include <thread>

namespace launcher::native::gogcom {

std::function<Response(const std::string &, const Headers &)> http;
Vault vault;
std::function<void()> start_sign_in;
std::function<void(const std::string &)> on_code;

#ifndef __ANDROID__
// No HTTPS of the launcher's own on the desktops yet (gog_android.cpp).
void platform_init() {}
#endif

namespace {

using controls::Json;
namespace fs = std::filesystem;

// GOG Galaxy's public client, which GOG's sign-in page sends back to
// embed.gog.com with a code (the same one other open GOG clients use).
const char *const kClientId = "46899977096215655";
const char *const kClientSecret = "9d85c43b1482497dbbce61f6e4aa173a433796eeae2ca8c5f6129f2dc4de46d9";
const char *const kRedirect = "https://embed.gog.com/on_login_success?origin=client";

double now_seconds() {
    using namespace std::chrono;
    return duration<double>(system_clock::now().time_since_epoch()).count();
}

void sleep_seconds(double s) {
    std::this_thread::sleep_for(std::chrono::milliseconds(int64_t(s * 1000)));
}

std::string host_of(const std::string &url) {
    size_t a = url.find("://");
    a = a == std::string::npos ? 0 : a + 3;
    const size_t b = url.find_first_of("/?#", a);
    return url.substr(a, b == std::string::npos ? std::string::npos : b - a);
}

std::string encode(const std::string &s) {
    std::string out;
    for (unsigned char c : s) {
        if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
            out.push_back(char(c));
        } else {
            char b[4];
            snprintf(b, sizeof b, "%%%02X", c);
            out += b;
        }
    }
    return out;
}

std::string query(const std::vector<std::pair<std::string, std::string>> &items) {
    std::string q;
    for (const auto &[k, v] : items)
        q += (q.empty() ? "" : "&") + encode(k) + "=" + encode(v);
    return q;
}

// A JSON value written as text: a string as it is, a number without a
// fraction (GOG's ids come either way).
std::string text_of(const Json *v) {
    if (!v)
        return "";
    if (v->type == Json::String)
        return v->s;
    if (v->type == Json::Number) {
        char b[32];
        snprintf(b, sizeof b, "%.0f", v->n);
        return b;
    }
    return "";
}

Failure http_failure(const std::string &url, int status) {
    Failure f;
    f.message = t("gogHttp", {{"host", host_of(url)}, {"code", std::to_string(status)}});
    f.signed_out = status == 401;
    f.status = status;
    return f;
}

// The body of `url`, tried again on a dropped connection or a server error.
bool get(const std::string &url, const Headers &headers, std::string *body, Failure *failure,
         int tries = 3) {
    Failure last;
    last.message = host_of(url);
    for (int attempt = 0; attempt < tries; ++attempt) {
        if (attempt > 0)
            sleep_seconds(1.5 * attempt);
        Response r = http ? http(url, headers) : Response{0, "", "no network"};
        if (r.status >= 200 && r.status < 300) {
            *body = std::move(r.body);
            return true;
        }
        if (r.status == 0) {
            last.message = r.error.empty() ? host_of(url) : r.error;
            last.status = 0;
            continue;
        }
        last = http_failure(url, r.status);
        if (r.status == 400 || r.status == 401 || r.status == 403 || r.status == 404)
            break;
    }
    *failure = last;
    return false;
}

bool get_json(const std::string &url, const Headers &headers, Json *out, Failure *failure) {
    std::string body, error;
    if (!get(url, headers, &body, failure))
        return false;
    if (!controls::json_parse(body, out, &error) || out->type != Json::Object) {
        failure->message = t("gogUnexpected", {{"host", host_of(url)}});
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// The sign-in's tokens: the platform's vault, else memory for this launch.

std::mutex g_tokens_m;
std::optional<std::string> g_memory;

std::optional<Json> load_tokens() {
    std::string text;
    {
        std::lock_guard<std::mutex> lock(g_tokens_m);
        if (g_memory)
            text = *g_memory;
    }
    if (text.empty() && vault.load)
        text = vault.load();
    Json j;
    std::string error;
    if (text.empty() || !controls::json_parse(text, &j, &error) || j.type != Json::Object)
        return std::nullopt;
    return j;
}

void save_tokens(const Json &j) {
    const std::string text = controls::json_write(j, 0);
    const bool kept = vault.save && vault.save(text);
    std::lock_guard<std::mutex> lock(g_tokens_m);
    if (kept) {
        g_memory.reset();
    } else {
        g_memory = text;
        fprintf(stderr, "[launcher] gog: no safe place for the sign-in, it lasts this launch\n");
    }
}

void erase_tokens() {
    if (vault.erase)
        vault.erase();
    std::lock_guard<std::mutex> lock(g_tokens_m);
    g_memory.reset();
}

bool token(const std::vector<std::pair<std::string, std::string>> &grant, Failure *failure) {
    std::vector<std::pair<std::string, std::string>> items = {{"client_id", kClientId},
                                                              {"client_secret", kClientSecret}};
    items.insert(items.end(), grant.begin(), grant.end());
    Json o;
    if (!get_json("https://auth.gog.com/token?" + query(items), {}, &o, failure))
        return false;
    const std::string access = o.str("access_token", ""), refresh = o.str("refresh_token", "");
    if (access.empty() || refresh.empty()) {
        failure->message = t("gogUnexpected", {{"host", "auth.gog.com"}});
        return false;
    }
    Json tokens = Json::object();
    tokens.set("access", Json::string(access));
    tokens.set("refresh", Json::string(refresh));
    tokens.set("expires", Json::number(now_seconds() + o.num("expires_in", 3600)));
    if (auto old = load_tokens(); old && old->get("name"))
        tokens.set("name", *old->get("name"));
    save_tokens(tokens);
    return true;
}

// The Authorization header, the token renewed when it is about to run out.
bool auth_headers(Headers *out, Failure *failure) {
    std::lock_guard<std::mutex> refreshing([]() -> std::mutex & {
        static std::mutex m;
        return m;
    }());
    auto tokens = load_tokens();
    if (!tokens || tokens->str("refresh", "").empty()) {
        failure->message = t("gogSignInFirst");
        failure->signed_out = true;
        return false;
    }
    if (tokens->num("expires", 0) - now_seconds() < 300) {
        Failure f;
        if (!token({{"grant_type", "refresh_token"}, {"refresh_token", tokens->str("refresh", "")}}, &f) &&
            f.status >= 400 && f.status < 500) {
            // GOG refused the refresh token: the sign-in is gone.
            erase_tokens();
            failure->message = t("gogExpired");
            failure->signed_out = true;
            return false;
        }
        // Offline or a server error: the sign-in is still good, try later.
        tokens = load_tokens();
    }
    *out = {{"Authorization", "Bearer " + (tokens ? tokens->str("access", "") : "")}};
    return true;
}

// ---------------------------------------------------------------------------
// GOG's signed CDN links, one per product, renewed before they run out.

struct Link {
    std::string format;
    std::map<std::string, std::string> params;
    double expires = 0;
};

class Links {
  public:
    bool url(const std::string &product, const std::string &path, bool renew, std::string *out,
             Failure *failure) {
        Link l;
        {
            std::lock_guard<std::mutex> lock(m_);
            auto it = links_.find(product);
            if (!renew && it != links_.end() && it->second.expires - now_seconds() >= 120)
                l = it->second;
        }
        if (l.format.empty()) {
            Headers h;
            Json o;
            if (!auth_headers(&h, failure) ||
                !get_json("https://content-system.gog.com/products/" + product +
                              "/secure_link?generation=2&_version=2&path=/",
                          h, &o, failure))
                return false;
            const Json *all = o.get("urls");
            const Json *best = nullptr;
            int priority = -1 << 30;
            if (all)
                for (const Json &e : all->a)
                    if (!e.boolean("fallback_only", false) && int(e.num("priority", 0)) > priority) {
                        best = &e;
                        priority = int(e.num("priority", 0));
                    }
            if (!best && all && !all->a.empty())
                best = &all->a.front();
            const Json *params = best ? best->get("parameters") : nullptr;
            if (!best || best->str("url_format", "").empty() || !params) {
                failure->message = t("gogNoLink");
                return false;
            }
            l.format = best->str("url_format", "");
            for (const Json::Member &p : params->o)
                l.params[p.key] = text_of(&p.value);
            l.expires = params->num("expires_at", now_seconds() + 3000);
            std::lock_guard<std::mutex> lock(m_);
            links_[product] = l;
        }
        auto p = l.params;
        p["path"] += path;
        std::string s = l.format.find("{path}") != std::string::npos ? l.format : l.format + "{path}";
        for (const auto &[k, v] : p) {
            const std::string key = "{" + k + "}";
            for (size_t at = s.find(key); at != std::string::npos; at = s.find(key, at + v.size()))
                s.replace(at, key.size(), v);
        }
        *out = s;
        return true;
    }

  private:
    std::mutex m_;
    std::map<std::string, Link> links_;
};

// ---------------------------------------------------------------------------
// Builds and depots.

struct Build {
    std::string id, version, link;
};

// A build's or depot's description: zlib-packed JSON (sometimes plain).
bool meta(const std::string &data, Json *out, Failure *failure) {
    std::string raw, error;
    if (data.empty() || data[0] != '{') {
        if (!unpack(data, &raw))
            raw = data;
    } else {
        raw = data;
    }
    if (!controls::json_parse(raw, out, &error) || out->type != Json::Object) {
        failure->message = t("gogUnexpected", {{"host", "gog.com"}});
        return false;
    }
    return true;
}

std::mutex g_builds_m;
std::map<std::string, std::pair<Build, Json>> g_builds;

// The build the installer's manifests describe (launcher-games.json
// "gogBuild"), else the newest, and its description.
bool build_for(const InstallerSpec &installer, const std::string &id, Build *build, Json *desc,
               Failure *failure) {
    const std::string want = !id.empty() ? id : installer.gog_build;
    const std::string key = installer.gog_id + "/" + want;
    {
        std::lock_guard<std::mutex> lock(g_builds_m);
        if (auto it = g_builds.find(key); it != g_builds.end()) {
            *build = it->second.first;
            *desc = it->second.second;
            return true;
        }
    }
    Json o;
    if (!get_json("https://content-system.gog.com/products/" + installer.gog_id +
                      "/os/windows/builds?generation=2",
                  {}, &o, failure))
        return false;
    std::vector<Build> all;
    if (const Json *items = o.get("items"))
        for (const Json &i : items->a)
            if (!i.str("link", "").empty())
                all.push_back({text_of(i.get("build_id")), i.str("version_name", ""), i.str("link", "")});
    const Build *b = nullptr;
    for (const Build &x : all)
        if (!b && (want.empty() || x.id == want))
            b = &x;
    if (!b) {
        failure->message = t("gogNoBuild", {{"name", installer.title.text()}});
        return false;
    }
    std::string data;
    if (!get(b->link, {}, &data, failure) || !meta(data, desc, failure))
        return false;
    *build = *b;
    std::lock_guard<std::mutex> lock(g_builds_m);
    g_builds[key] = {*build, *desc};
    return true;
}

std::vector<const Json *> depots(const Json &build, const std::string &language) {
    std::vector<const Json *> out;
    if (const Json *ds = build.get("depots"))
        for (const Json &d : ds->a) {
            bool fits = true;
            if (const Json *langs = d.get("languages")) {
                fits = false;
                for (const Json &l : langs->a)
                    fits = fits || l.s == "*" || l.s == language;
            }
            if (fits)
                out.push_back(&d);
        }
    return out;
}

std::string lower(std::string s) {
    for (char &c : s)
        c = char(tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string join(const std::string &a, const std::string &b) {
    return a.empty() || a.back() == '/' ? a + b : a + "/" + b;
}

int64_t file_size(const std::string &path) {
    std::error_code ec;
    const auto n = fs::file_size(path, ec);
    return ec ? 0 : int64_t(n);
}

// ---------------------------------------------------------------------------
// MD5 (RFC 1321), for GOG's chunk sums.

struct Md5 {
    uint32_t a = 0x67452301, b = 0xefcdab89, c = 0x98badcfe, d = 0x10325476;
    uint64_t len = 0;
    uint8_t buf[64];
    size_t have = 0;

    static uint32_t rol(uint32_t x, int n) {
        return (x << n) | (x >> (32 - n));
    }

    void block(const uint8_t *p) {
        static const uint32_t k[64] = {
            0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613,
            0xfd469501, 0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193,
            0xa679438e, 0x49b40821, 0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d,
            0x02441453, 0xd8a1e681, 0xe7d3fbc8, 0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed,
            0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a, 0xfffa3942, 0x8771f681, 0x6d9d6122,
            0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70, 0x289b7ec6, 0xeaa127fa,
            0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665, 0xf4292244,
            0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
            0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb,
            0xeb86d391};
        static const int r[64] = {7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
                                  5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20,
                                  4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
                                  6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21};
        uint32_t m[16];
        for (int i = 0; i < 16; ++i)
            m[i] = uint32_t(p[i * 4]) | uint32_t(p[i * 4 + 1]) << 8 | uint32_t(p[i * 4 + 2]) << 16 |
                   uint32_t(p[i * 4 + 3]) << 24;
        uint32_t A = a, B = b, C = c, D = d;
        for (int i = 0; i < 64; ++i) {
            uint32_t f;
            int g;
            if (i < 16) {
                f = (B & C) | (~B & D);
                g = i;
            } else if (i < 32) {
                f = (D & B) | (~D & C);
                g = (5 * i + 1) % 16;
            } else if (i < 48) {
                f = B ^ C ^ D;
                g = (3 * i + 5) % 16;
            } else {
                f = C ^ (B | ~D);
                g = (7 * i) % 16;
            }
            const uint32_t tmp = D;
            D = C;
            C = B;
            B = B + rol(A + f + k[i] + m[g], r[i]);
            A = tmp;
        }
        a += A, b += B, c += C, d += D;
    }

    void update(const uint8_t *p, size_t n) {
        len += n;
        while (n) {
            const size_t take = std::min(n, 64 - have);
            memcpy(buf + have, p, take);
            have += take, p += take, n -= take;
            if (have == 64) {
                block(buf);
                have = 0;
            }
        }
    }

    std::string hex() {
        const uint64_t bits = len * 8;
        const uint8_t pad = 0x80, zero = 0;
        update(&pad, 1);
        while (have != 56)
            update(&zero, 1);
        uint8_t l[8];
        for (int i = 0; i < 8; ++i)
            l[i] = uint8_t(bits >> (8 * i));
        update(l, 8);
        char out[33];
        const uint32_t v[4] = {a, b, c, d};
        for (int i = 0; i < 16; ++i)
            snprintf(out + i * 2, 3, "%02x", (v[i / 4] >> (8 * (i % 4))) & 0xff);
        return std::string(out, 32);
    }
};

} // namespace

std::string md5_hex(const void *data, size_t size) {
    Md5 m;
    m.update(static_cast<const uint8_t *>(data), size);
    return m.hex();
}

bool unpack(const std::string &data, std::string *out, int64_t expected) {
    if (data.size() <= 6)
        return false;
    const uint8_t cmf = uint8_t(data[0]), flg = uint8_t(data[1]);
    if ((cmf & 0x0f) != 8 || ((uint16_t(cmf) << 8) | flg) % 31 != 0)
        return false;
    size_t size = 0;
    void *bytes = tinfl_decompress_mem_to_heap(data.data() + 2, data.size() - 2, &size, 0);
    if (!bytes)
        return false;
    out->assign(static_cast<const char *>(bytes), size);
    mz_free(bytes);
    return expected < 0 || int64_t(size) == expected;
}

bool available() {
    return http && start_sign_in;
}

std::string login_url() {
    return "https://auth.gog.com/auth?" + query({{"client_id", kClientId},
                                                 {"redirect_uri", kRedirect},
                                                 {"response_type", "code"},
                                                 {"layout", "client2"}});
}

std::string code_from(const std::string &url) {
    if (host_of(url) != "embed.gog.com")
        return "";
    const size_t path = url.find("embed.gog.com") + strlen("embed.gog.com");
    if (url.compare(path, strlen("/on_login_success"), "/on_login_success") != 0)
        return "";
    const size_t q = url.find('?');
    if (q == std::string::npos)
        return "";
    std::string rest = url.substr(q + 1);
    for (size_t at = 0; at < rest.size();) {
        size_t end = rest.find('&', at);
        if (end == std::string::npos)
            end = rest.size();
        const std::string item = rest.substr(at, end - at);
        if (item.rfind("code=", 0) == 0)
            return item.substr(5);
        at = end + 1;
    }
    return "";
}

std::optional<std::string> account() {
    auto t = load_tokens();
    if (!t)
        return std::nullopt;
    return t->str("name", "");
}

void sign_out() {
    erase_tokens();
}

bool sign_in(const std::string &code, std::string *name, Failure *failure) {
    if (!token({{"grant_type", "authorization_code"}, {"code", code}, {"redirect_uri", kRedirect}},
               failure))
        return false;
    name->clear();
    Headers h;
    Json u;
    Failure ignored;
    if (auth_headers(&h, &ignored) &&
        get_json("https://embed.gog.com/userData.json", h, &u, &ignored) &&
        !u.str("username", "").empty()) {
        *name = u.str("username", "");
        if (auto tokens = load_tokens()) {
            tokens->set("name", Json::string(*name));
            save_tokens(*tokens);
        }
    }
    return true;
}

bool owned(std::set<std::string> *ids, Failure *failure) {
    Headers h;
    Json o;
    if (!auth_headers(&h, failure))
        return false;
    if (!get_json("https://embed.gog.com/user/data/games", h, &o, failure)) {
        if (failure->signed_out) {
            erase_tokens();
            failure->message = t("gogExpired");
        }
        return false;
    }
    ids->clear();
    if (const Json *list = o.get("owned"))
        for (const Json &v : list->a)
            ids->insert(text_of(&v));
    return true;
}

std::string depot_language(const std::string &code) {
    static const std::map<std::string, std::string> map = {
        {"en", "en-US"}, {"ru", "ru-RU"}, {"cs", "cs-CZ"}, {"de", "de-DE"}, {"es", "es-ES"},
        {"fr", "fr-FR"}, {"it", "it-IT"}, {"hu", "hu-HU"}, {"pl", "pl-PL"}, {"zh-Hans", "zh-Hans"}};
    auto it = map.find(code);
    return it == map.end() ? code : it->second;
}

bool estimate(const InstallerSpec &installer, const std::string &language, int64_t *bytes,
              Failure *failure) {
    Build b;
    Json desc;
    if (!build_for(installer, "", &b, &desc, failure))
        return false;
    *bytes = 0;
    for (const Json *d : depots(desc, depot_language(language)))
        *bytes += int64_t(d->num("size", 0));
    return true;
}

int64_t Plan::bytes() const {
    int64_t n = 0;
    for (const File &f : files)
        n += f.size;
    return n;
}

std::string place(const std::string &path, const std::string &dest) {
    std::string url = dest;
    size_t at = 0;
    while (at < path.size()) {
        size_t end = path.find('/', at);
        if (end == std::string::npos)
            end = path.size();
        const std::string part = path.substr(at, end - at);
        if (!part.empty()) {
            const std::string found = entry(url, part);
            url = found.empty() ? join(url, part) : found;
        }
        at = end + 1;
    }
    return url;
}

bool plan(const InstallerSpec &installer, const std::string &language, const std::string &build_id,
          const Config &config, const std::string &manifest_dir, const std::string &base,
          const std::function<bool()> &go_on, Plan *out, Failure *failure) {
    Build build;
    Json b;
    if (!build_for(installer, build_id, &build, &b, failure))
        return false;
    std::string host = host_of(build.link);
    if (host.empty())
        host = "gog-cdn-fastly.gog.com";
    // The manifest of the same build in this language ("gog-<id>-ru.json").
    std::string manifest_name;
    for (const std::string &m : installer.manifests)
        if (manifest_name.empty() && m.size() > language.size() + 6 &&
            m.compare(m.size() - language.size() - 6, std::string::npos, "-" + language + ".json") == 0)
            manifest_name = m;
    Manifest manifest;
    bool have_manifest = false;
    if (!manifest_name.empty() && !manifest_dir.empty()) {
        std::string text;
        have_manifest = read_text(join(manifest_dir, manifest_name), &text) && parse_manifest(text, &manifest);
    }
    std::map<std::string, const ManifestFile *> known;
    for (const ManifestFile &f : manifest.files)
        known[lower(f.path)] = &f;
    std::map<std::string, File> files;
    std::vector<std::string> order;
    for (const Json *d : depots(b, depot_language(language))) {
        const std::string m = d->str("manifest", "");
        if (m.size() <= 4)
            continue;
        if (!go_on()) {
            failure->message.clear();
            return false;
        }
        std::string product = text_of(d->get("productId"));
        if (product.empty())
            product = installer.gog_id;
        std::string data;
        Json depot;
        if (!get("https://" + host + "/content-system/v2/meta/" + m.substr(0, 2) + "/" + m.substr(2, 2) +
                     "/" + m,
                 {}, &data, failure) ||
            !meta(data, &depot, failure))
            return false;
        const Json *dj = depot.get("depot");
        const Json *items = dj ? dj->get("items") : nullptr;
        if (!items)
            continue;
        for (const Json &it : items->a) {
            if (it.str("type", "") != "DepotFile" || it.str("path", "").empty())
                continue;
            std::string path = it.str("path", "");
            std::replace(path.begin(), path.end(), '\\', '/');
            bool bad = false;
            for (size_t at = 0; at <= path.size();) {
                size_t end = path.find('/', at);
                if (end == std::string::npos)
                    end = path.size();
                const std::string part = path.substr(at, end - at);
                bad = bad || part == ".." || part == ".";
                at = end + 1;
            }
            if (bad || ::launcher::excluded(path, config.exclude))
                continue;
            File f;
            if (const Json *chunks = it.get("chunks"))
                for (const Json &c : chunks->a) {
                    const std::string md = c.str("md5", ""), pm = c.str("compressedMd5", "");
                    if (md.empty() || pm.empty() || !c.get("size"))
                        continue;
                    f.chunks.push_back({md, pm, int(c.num("size", 0))});
                    f.size += int64_t(c.num("size", 0));
                }
            const std::string key = lower(path);
            auto k = known.find(key);
            f.path = k != known.end() ? k->second->path : path;
            f.sha256 = k != known.end() ? k->second->sha256 : "";
            f.product = product;
            if (!files.count(key))
                order.push_back(key);
            // A later depot (the language's) wins over the common one.
            files[key] = std::move(f);
        }
    }
    if (have_manifest) {
        // GOG Galaxy's own installer extras (app/) are not in the depots.
        std::vector<std::string> missing;
        for (const ManifestFile &f : manifest.files) {
            const std::string key = lower(f.path);
            if (key.rfind("app/", 0) == 0)
                continue;
            auto it = files.find(key);
            if (it == files.end() || it->second.size != f.size)
                missing.push_back(f.path);
        }
        if (!missing.empty()) {
            std::string list;
            for (size_t i = 0; i < missing.size() && i < 8; ++i)
                list += (i ? ", " : "") + missing[i];
            failure->message = t("gogMissingFiles", {{"list", list}});
            return false;
        }
    }
    if (files.empty()) {
        failure->message = t("gogMissingFiles", {{"list", ""}});
        return false;
    }
    out->installer = installer;
    out->source = {installer.gog_id, build.id, language};
    out->manifest_name = manifest_name;
    out->files.clear();
    for (const std::string &k : order)
        out->files.push_back(files[k]);
    out->dest = join(base, installer.folder);
    return true;
}

namespace {

struct Fetched {
    bool ok = false;
    std::string data;
    Failure failure;
};

Fetched fetch(const Chunk &c, const std::string &product, Links &links,
              const std::shared_ptr<std::atomic<bool>> &stop) {
    Fetched r;
    r.failure.message = t("gogDamaged");
    for (int attempt = 0; attempt < 5 && !stop->load(); ++attempt) {
        std::string url, z, plain;
        Failure f;
        const std::string path =
            "/" + c.packed_md5.substr(0, 2) + "/" + c.packed_md5.substr(2, 2) + "/" + c.packed_md5;
        if (links.url(product, path, attempt > 1, &url, &f) && get(url, {}, &z, &f, 1)) {
            if (md5_hex(z.data(), z.size()) == c.packed_md5 && unpack(z, &plain, c.size) &&
                md5_hex(plain.data(), plain.size()) == c.md5) {
                r.ok = true;
                r.data = std::move(plain);
                return r;
            }
            f.message = t("gogDamaged");
        }
        r.failure = f;
        if (f.signed_out)
            return r;
        sleep_seconds(0.7 * (attempt + 1));
    }
    return r;
}

// Hex of a SHA-256 kept going, without ending it.
std::string peek(const Sha256 &h) {
    Sha256 copy = h;
    return copy.hex();
}

} // namespace

Outcome run(const Plan &plan, const ProgressFn &progress) {
    constexpr size_t kParallel = 8;
    const std::string &dest = plan.dest;
    Progress p;
    p.name = plan.installer.title.text().empty() ? plan.installer.folder : plan.installer.title.text();
    p.phase = Progress::Checking;
    auto last = std::chrono::steady_clock::time_point{};
    bool cancelled = false;
    auto report = [&](bool force = false) {
        const auto now = std::chrono::steady_clock::now();
        if (!force && now - last < std::chrono::milliseconds(200))
            return !cancelled;
        last = now;
        if (!progress(p))
            cancelled = true;
        return !cancelled;
    };
    std::error_code ec;
    fs::create_directories(dest, ec);
    InstallMarker marker;
    marker.installer = plan.installer.id;
    marker.setup = "GOG.com";
    marker.manifest = plan.manifest_name;
    marker.games = plan.installer.games;
    marker.gog = plan.source;
    if (!marker.write(dest))
        return Outcome::fail(t("installFailed", {{"reason", join(dest, InstallMarker::kName)}}));

    // What is there already: whole files and the start of others.
    struct Start {
        size_t chunk = 0;
        int64_t offset = 0;
    };
    std::vector<Start> start(plan.files.size());
    std::vector<Sha256> hashers(plan.files.size());
    std::vector<std::string> present(plan.files.size());
    p.files_total = int(plan.files.size());
    for (size_t i = 0; i < plan.files.size(); ++i) {
        present[i] = entry(dest, plan.files[i].path);
        if (!present[i].empty())
            p.bytes_total += std::min(plan.files[i].size, file_size(present[i]));
    }
    if (!report(true))
        return Outcome::cancel();
    std::vector<std::string> broken;
    std::vector<char> buf;
    for (size_t i = 0; i < plan.files.size(); ++i) {
        const File &f = plan.files[i];
        p.current = f.path;
        if (!present[i].empty()) {
            const int64_t have = file_size(present[i]);
            FILE *in = fopen(present[i].c_str(), "rb");
            Sha256 h;
            size_t done = 0;
            int64_t offset = 0;
            for (const Chunk &c : f.chunks) {
                if (!in || offset + c.size > have)
                    break;
                buf.resize(size_t(c.size));
                if (fread(buf.data(), 1, buf.size(), in) != buf.size() ||
                    md5_hex(buf.data(), buf.size()) != c.md5)
                    break;
                h.update(reinterpret_cast<const uint8_t *>(buf.data()), buf.size());
                offset += c.size;
                ++done;
                p.bytes_done += c.size;
                if (!report()) {
                    fclose(in);
                    return Outcome::cancel();
                }
            }
            if (in)
                fclose(in);
            start[i] = {done, offset};
            hashers[i] = h;
            if (done == f.chunks.size() && offset == f.size) {
                if (!f.sha256.empty() && peek(h) != f.sha256) {
                    // Whole by GOG's sums but not the manifest's: fetched again.
                    start[i] = {};
                    hashers[i] = Sha256();
                } else if (have != f.size) {
                    fs::resize_file(present[i], uintmax_t(f.size), ec);
                }
            }
        } else if (f.chunks.empty()) {
            const std::string at = place(f.path, dest);
            fs::create_directories(fs::path(at).parent_path(), ec);
            if (FILE *o = fopen(at.c_str(), "wb"))
                fclose(o);
        }
        p.files_done = int(i + 1);
        if (!report())
            return Outcome::cancel();
    }
    // The chunks still to fetch, in file order.
    struct Job {
        size_t file, chunk;
    };
    std::vector<Job> jobs;
    int64_t need = 0;
    for (size_t i = 0; i < plan.files.size(); ++i)
        for (size_t c = start[i].chunk; c < plan.files[i].chunks.size(); ++c) {
            jobs.push_back({i, c});
            need += plan.files[i].chunks[c].size;
        }
    uint64_t free = 0;
    if (need > 0 && os_free_space(dest.c_str(), &free) == 0 && free > 0 &&
        free < uint64_t(need) + (64ull << 20))
        return Outcome::fail(t("noSpace", {{"need", bytes(need)}, {"free", bytes(int64_t(free))}}));

    p.phase = Progress::Downloading;
    p.files_total = int(plan.files.size());
    p.files_done = 0;
    for (size_t i = 0; i < plan.files.size(); ++i)
        if (start[i].chunk == plan.files[i].chunks.size())
            ++p.files_done;
    p.bytes_total = plan.bytes();
    p.bytes_done = plan.bytes() - need;
    if (!report(true))
        return Outcome::cancel();

    Links links;
    auto stop = std::make_shared<std::atomic<bool>>(false);
    std::deque<std::future<Fetched>> window;
    size_t next = 0;
    FILE *out = nullptr;
    size_t current = SIZE_MAX;
    auto finish = [&](Outcome o) {
        stop->store(true);
        for (auto &w : window)
            w.wait();
        if (out)
            fclose(out);
        return o;
    };
    for (const Job &job : jobs) {
        while (window.size() < kParallel && next < jobs.size()) {
            const Job j = jobs[next++];
            const Chunk c = plan.files[j.file].chunks[j.chunk];
            const std::string product = plan.files[j.file].product;
            window.push_back(std::async(std::launch::async, [c, product, &links, stop] {
                return fetch(c, product, links, stop);
            }));
        }
        const File &f = plan.files[job.file];
        if (job.file != current) {
            if (out)
                fclose(out);
            out = nullptr;
            const std::string at = place(f.path, dest);
            fs::create_directories(fs::path(at).parent_path(), ec);
            if (!fs::exists(at, ec))
                if (FILE *o = fopen(at.c_str(), "wb"))
                    fclose(o);
            fs::resize_file(at, uintmax_t(start[job.file].offset), ec);
            out = fopen(at.c_str(), "r+b");
            if (!out)
                return finish(Outcome::fail(t("installFailed", {{"reason", at}})));
            fseeko(out, 0, SEEK_END);
            current = job.file;
            if (start[job.file].offset == 0)
                hashers[job.file] = Sha256();
            p.current = f.path;
        }
        // Wait for the chunk, still reporting so a cancel is heard.
        auto &front = window.front();
        while (front.wait_for(std::chrono::milliseconds(200)) != std::future_status::ready)
            if (!report(true))
                return finish(Outcome::cancel());
        Fetched got = front.get();
        window.pop_front();
        if (!got.ok)
            return finish(Outcome::fail(got.failure.message));
        if (fwrite(got.data.data(), 1, got.data.size(), out) != got.data.size())
            return finish(Outcome::fail(t("installFailed", {{"reason", strerror(errno)}})));
        hashers[job.file].update(reinterpret_cast<const uint8_t *>(got.data.data()), got.data.size());
        p.bytes_done += int64_t(got.data.size());
        if (job.chunk == f.chunks.size() - 1) {
            fflush(out);
            fclose(out);
            out = nullptr;
            current = SIZE_MAX;
            if (!f.sha256.empty() && peek(hashers[job.file]) != f.sha256) {
                broken.push_back(f.path);
                fs::remove(place(f.path, dest), ec);
            }
            ++p.files_done;
        }
        if (!report())
            return finish(Outcome::cancel());
    }
    finish(Outcome{});
    report(true);
    if (!broken.empty()) {
        std::string list;
        for (size_t i = 0; i < broken.size() && i < 8; ++i)
            list += (i ? ", " : "") + broken[i];
        return Outcome::fail(
            t("gogVerifyFailed", {{"count", std::to_string(broken.size())}, {"list", list}}));
    }
    fs::remove(join(dest, InstallMarker::kName), ec);
    return {};
}

} // namespace launcher::native::gogcom
