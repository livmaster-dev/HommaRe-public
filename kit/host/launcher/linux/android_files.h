// android_files.h - the native launcher's files on Android: what the
// system's pickers hand back (content URIs, not paths) made into paths the
// launcher and innoextract read, and the app's own folders.
//
// On a Chromebook the player downloads the GOG offline installers with the
// Files app and picks them here, or picks a folder holding them or an
// installed copy of the game. Installers are linked by name into a folder of
// the app's own (each link is /proc/self/fd/<n>, a descriptor the picker
// granted and innoextract inherits and reads through, so the 2-4 GB slices
// are read where they are; Android would not let it open them again by
// name); where the system will not even give a document's size through its
// link, the document is copied there instead. An installed copy is copied
// into the launcher's Games folder, as an install would put it.
#pragma once
#include "installer.h"
#include "text.h"

#include <functional>
#include <string>
#include <vector>

namespace launcher::native::android {

// The app's external files folder (Android/data/<package>/files): the host's
// resources, the launcher's Games folder and the profile are there.
std::string data_dir();

// Makes the picked documents readable by path: fills *paths with what
// Model::accept takes (the linked installers' folder, a copied game).
using Materialize = std::function<Outcome(const ProgressFn &progress, std::vector<std::string> *paths)>;

// Shows the system's picker for installers (several files) or a folder.
// `done` gets the work that turns the choice into paths (run it off the main
// thread: a copy takes minutes), on the activity's thread; nothing when the
// player cancelled. A copied game goes into `games_dir`, without the files
// `exclude` names (launcher-games.json, tools/stage_game_files.py's rule).
void pick(bool folder, const std::string &games_dir, const std::vector<std::string> &exclude,
          std::function<void(Materialize)> done);

// Lets go of the last pick (its descriptors, its links and any copies) once
// its installs are done.
void forget_picked();

// The players' saves and settings of every game in the app (profile/ and
// profiles/ in the app's files: *.sav and *.cfg) into a ZIP at `zip_path`,
// their paths kept; the count, or -1 with *error set.
int export_saves(const std::string &zip_path, std::string *error);
// The same back from a ZIP: only *.sav and *.cfg under profile/ or
// profiles/, nothing that climbs out. A file it replaces goes first to
// <files>/Saves replaced/<when>/, given in *kept (empty when none was
// replaced). The count, or -1 with *error set.
int import_saves(const std::string &zip_path, std::string *kept, std::string *error);

// Hands the logs (the host's runs, how the runs before ended, the device) to
// the system's share sheet, zipped (RecompActivity.shareLogs). On the main
// thread.
void share_logs();

// What covers the window's edges (the camera's cutout, system bars that show),
// in pixels: left, top, right, bottom. False before the window is up.
bool system_insets(int out[4]);

// A character drawn by Android's own text (RecompActivity.launcherGlyph):
// text.h's set_system_glyphs.
bool system_glyph(uint32_t cp, float size, bool bold, SystemGlyph *out);

} // namespace launcher::native::android
