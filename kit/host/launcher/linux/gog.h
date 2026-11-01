// gog.h - installing a game straight from the player's GOG.com library, as
// the SwiftUI launcher does (apple/LauncherGog.swift, whose GOG sign-in,
// token, CDN link and chunk code came from CyPort, MIT): the player signs in
// on GOG's own page, the launcher checks the account owns the product, then
// downloads the build's GOG Galaxy (generation 2) depot files for one
// language into the Games folder, where it finds them as it finds an install
// from an installer.
//
// What is kept is what an install from the offline installer keeps: the
// depot files minus launcher-games.json "exclude". GOG's MD5 of each chunk
// (packed and unpacked) is checked as it arrives, and each file's SHA-256
// against the language's install manifest. A file is written in place, chunk
// after chunk, so an interrupted download resumes from the last chunk that
// checks out; until every file is there the folder's .recomp-install.json
// (setup "GOG.com", with the product, build and language) marks it
// unfinished, in the format the SwiftUI launcher writes and reads.
//
// The platform brings HTTPS and a safe place for the sign-in (Android:
// RecompActivity over JNI, gog_android.cpp); where it brings none, GOG.com is
// not offered.
#pragma once
#include "config.h"
#include "installer.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace launcher::native::gogcom {

using Headers = std::vector<std::pair<std::string, std::string>>;

// An HTTP answer: `status` 0 when there was no answer (`error` says why).
struct Response {
    int status = 0;
    std::string body, error;
};

// The platform's HTTPS GET; called from several threads at once.
extern std::function<Response(const std::string &url, const Headers &headers)> http;

// Where the sign-in's tokens are kept, never in a file of the launcher's or
// the log: a JSON object as text. When `save` fails they are kept in memory,
// for this launch only.
struct Vault {
    std::function<bool(const std::string &)> save;
    std::function<std::string()> load;
    std::function<void()> erase;
};
extern Vault vault;

// The platform's sign-in page: shows login_url(); the code the page lands
// on comes back through on_code ("" when the player closed it).
extern std::function<void()> start_sign_in;
// Set by the launcher; called from any thread.
extern std::function<void(const std::string &code)> on_code;

// Sets up http, vault and start_sign_in where the platform has them (on the
// launcher's main thread).
void platform_init();

// GOG.com can be offered here.
bool available();

// What went wrong, in the player's words; `signed_out` when GOG no longer
// takes the sign-in.
struct Failure {
    std::string message;
    bool signed_out = false;
    int status = 0;
};

// The page the player signs in on, and the code in the page it lands on
// ("" when `url` is not that page).
std::string login_url();
std::string code_from(const std::string &url);

// The signed-in account's name ("" when GOG gave none), nothing when no one is.
std::optional<std::string> account();
void sign_out();
// Trades the sign-in page's code for tokens; the account's name.
bool sign_in(const std::string &code, std::string *name, Failure *failure);
// The GOG ids of the products the account owns.
bool owned(std::set<std::string> *ids, Failure *failure);

// GOG's language of the game's files for a launcher language code.
std::string depot_language(const std::string &code);
// About how much the language's depots of the installer's build hold.
bool estimate(const InstallerSpec &installer, const std::string &language, int64_t *bytes,
              Failure *failure);

struct Chunk {
    std::string md5, packed_md5;
    int size = 0;
};

struct File {
    // The manifest's spelling when there is a manifest for the language.
    std::string path;
    int64_t size = 0;
    std::vector<Chunk> chunks;
    // The manifest's SHA-256 ("" without a manifest).
    std::string sha256;
    // The GOG product whose CDN holds its chunks.
    std::string product;
};

struct Plan {
    InstallerSpec installer;
    InstallMarker::Gog source;
    std::string manifest_name, dest;
    std::vector<File> files;
    int64_t bytes() const;
};

// The files of `installer` in `language` (a launcher code), of build
// `build_id` ("" for the one launcher-games.json names, else the newest),
// and where they go under `base`. `go_on` false cancels.
bool plan(const InstallerSpec &installer, const std::string &language, const std::string &build_id,
          const Config &config, const std::string &manifest_dir, const std::string &base,
          const std::function<bool()> &go_on, Plan *out, Failure *failure);

// Downloads and checks what `plan` lists that is not already there and
// whole.
Outcome run(const Plan &plan, const ProgressFn &progress);

// `path` under `dest` through what is already there, each part matched
// without case; parts not there yet keep `path`'s spelling.
std::string place(const std::string &path, const std::string &dest);

std::string md5_hex(const void *data, size_t size);
// The bytes of a zlib stream; false when `data` is none or does not come to
// `expected` bytes (-1: any).
bool unpack(const std::string &data, std::string *out, int64_t expected = -1);

} // namespace launcher::native::gogcom
