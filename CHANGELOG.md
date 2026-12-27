# Changelog

What changed for players in each release of HommaRe. The builds are in
[Releases](../../releases); the recompilation kit underneath keeps its own notes in
[kit/CHANGELOG.md](kit/CHANGELOG.md).

## 0.1-playable-583 (2026-12-27)

- **Faster on Mac, iPhone and iPad.** On a Mac, measured against 0.1-playable-457 with
  the same map, town and battle: a battle asks 20 % less of the processor for a frame
  (83 → 100 frames a second), one full of spell effects 36-46 % less (44-53 → 76-85),
  the map 8-11 % less. The picture is the same: the game's own code was made cheaper to
  run, and swords, shields, armour and other parts that move as one piece are placed by
  the graphics chip.
- **Softer shadows on a Mac, if you like:** *Settings → Shadows* in the launcher has
  *Original* (as before, and the default), *Soft*, and *Soft, detailed*, which also
  draws the shadows at twice the size.
- **Arena** (the original game): the +2 to Attack or Defence is given. The game marked
  the Arena as visited before asking, and then gave nothing.
- **With a frame limit the picture is not sent to the screen again when nothing in it
  changed:** at 60 on a 144 Hz screen the same frame went out twice, which cost the
  graphics chip work and made Metal's own counter show 105 frames (issue #62).
- **Mac, iPhone and iPad: the compiled shaders kept on disk are brought up to date.** The
  file stayed as the first run had left it, so shaders met later were compiled again at
  every start (issue #72).
- **The native menus' panels** have an even slate behind their text, where the game's
  gray picture was stretched into streaks.
- **iPhone and iPad:** the log goes straight to its file, so a report after a crash has
  its last lines.
- **Android and Chromebook, experimental:** one APK for the three games, by
  [DigitalCyberSoft](https://github.com/DigitalCyberSoft) and us: the launcher with the
  installation from GOG.com or from GOG's installers, the phone interface, the touch
  layer, the native menus and the command buttons, on phones, tablets, foldables and
  Chromebooks. The APK for 64-bit ARM is in the release
  ([how to install it](README.md#android)).

## 0.1-playable-457 (2026-11-12)

- **The launcher's settings fit their page on an opened foldable iPhone:** the list had
  outgrown the page there, with the language row drawn above it and the iCloud folder
  and *Done* under it. The settings now scroll inside the page; the title and *Done*
  stay in place.

## 0.1-playable-454 (2026-11-11)

- **The Czech, Italian and Spanish GOG releases:** the launcher installs them from
  GOG.com or from GOG's offline installers and checks every file, as it does the other
  languages. The menus, the skill wheel and the iPad and iPhone command panel speak the
  game's language; "Exit to Windows" and the ubi.com hint are reworded as in the others.
- **Profile and save names with your language's letters** in the German, French,
  Polish, Czech, Italian and Spanish releases: a name like "Hráč" or "Łukasz" was
  refused before (the Czech game's own default name among them). The English and
  Russian releases name things as before.

## 0.1-playable-451 (2026-11-07)

- **Your saves on all your devices, through iCloud Drive** (off until you turn it on):
  tick *iCloud Drive → Sync saves* in the launcher's *Settings* on each device. A Mac uses
  *iCloud Drive › HommaRe* by itself; on an iPad or iPhone, create that folder in iCloud
  Drive once and pick it (see [Saves on all your devices](README.md#saves-on-all-your-devices-icloud-drive)).
  The saves are copied when a game starts, while it runs, when it ends and when the app
  goes to the background, each game in its own folder. The game's own settings (each
  device's resolution) stay on each device. Whatever the sync replaces or deletes is
  kept for a while in the profile's `cloud-saves/backup` folder. It works with the DMG
  and with the IPA signed by your own Apple ID: no developer account is involved.
- **A skill wheel,** in all three games: a *Skills* plate beside OK in the level-up
  window and a sixth bookmark under the hero screen's five, drawn and placed by the
  game like its own buttons on every device; also *Skill wheel* on the iPad and iPhone
  command panel on the map, or the J key on a Mac,
  shows a hero class's skills and perks as a wheel over the game: its racial skill on
  top, its skills around the middle with the chance to be offered each (Hammers of
  Fate and Tribes of the East), the perks outward from their skill, the ultimate in the
  centre. It opens on the hero in view (the map's chosen one, the hero screen's, the
  level-up's) and rings what it has learnt in gold, with each skill's level, what it can
  take next in green and, at a level-up, the game's offers in blue. Tap or click a skill
  or a perk for what it does, what it needs and what it opens, with the lines drawn on
  the wheel; pinch or double-tap to zoom, Escape or J closes it on a Mac. Everything on
  it is read from your install's own tables, texts and icons, in the game's language,
  so each game shows its own rules.
- **The hero screen has no command panel any more** on iPad and iPhone: its *Skill
  wheel* is the screen's own sixth bookmark now. A garrison keeps the panel's *Split*.

## 0.1-playable-443 (2026-11-07)

- **iPhone and iPad: no more crashes while dragging** a stack, an artifact or a hero.
  Tribes of the East closed again and again, most of all with *Touch: Native* but with
  the cursor too: while the touch layer looked at what was being dragged it could read
  past the game's memory.
- **iPhone and iPad:** the app no longer closes now and then as it goes to the
  background or loses focus (the app switcher, Control Center). The launcher's closed
  window still answered the system keyboard and read freed memory.

## 0.1-playable-439 (2026-11-06)

- **The command panel on an iPad or an opened foldable iPhone** now stands at the left,
  right above the minimap on the map and above the hero's portrait in battle, two
  buttons wide, and its buttons are the size of the game's own round ones. It went to
  the top right before. On a phone it is where it was.
- **iPhone and iPad crash reports:** when the game closes on a fault, its log now keeps
  the whole report, iOS writes its own crash report (in *Settings → Privacy & Security →
  Analytics & Improvements → Analytics Data*, "HommaRe-…"), and the report names the
  thread that faulted. Please attach both to an issue if the game closes on you.

## 0.1-playable-433 (2026-11-05)

- **A command panel on iPad and iPhone,** in all three games: the camera buttons' panel
  now also carries the game's hotkeys for the screen you are on: the kingdom overview,
  objectives, heroes' mana, sleep, dig, the underground, the Tear of Asha map, quick
  save and load on the map; creature info, the initiative bar, wait, Ctrl's melee
  attack and Shift's split in battle, arrange and start before it. Its blue arrow opens
  all of them with their names; hold a button and drag it to reorder. The panel keeps
  clear of the game's own buttons, leaves out a command whose button the game shows,
  and presses the keys your profile binds. *Command buttons* in the launcher turns it
  off.
- **Native touch (new, off by default):** *Touch: Native* in the launcher hands a
  finger's taps to the game at their point, with no cursor to steer. Rest a finger on a
  creature, a hero or a stack for its short card, with a light tick of the phone when it
  comes; it stays after you lift. Tap the card for the full one, anywhere else to close
  it. In battle the first tap shows the move or the attack with its damage, a second
  tap acts. The cards show a hand instead of the right mouse button. Movies and loading
  screens take a tap as a key.
- **iPhone:** the jog dial's hidden disc no longer catches a finger beside the phone's
  button rows (Tribes of the East could close after a long press there). On a foldable
  iPhone the safe area no longer changes every frame (that filled the log with hundreds
  of megabytes).

## 0.1-playable-421 (2026-10-31)

- **German, French and Polish GOG releases,** in all three games: install them from
  GOG.com or from their installer files. The launcher tells each language's installer
  apart and checks it against its own file list, the game's "exit to Windows" and ubi.com
  hints are rewritten in each language, and the native screens speak it too. Their words
  are a first translation; corrections from native speakers are welcome.
- **Hammers of Fate in a local network game no longer crashes,** at the start of a game
  or later on the joining side, in the create menu on the host. The game's network
  threads need more stack than HommaRe gave them.
- **The original game's arithmetic, on every device.** HommaRe now rounds the way the
  original game asks and gets the same results on a Mac, an iPhone and a Linux PC. Its
  game database checksum now matches the original's, so creating a game on ubi-gs works
  in Hammers of Fate and Tribes of the East. Builds before this one compute differently:
  for network games, update every device you play on together.
- **More native screens,** in all three games: Load and Save in local network and
  hot-seat games, and the players of a loaded network game. Save is native in Hammers of
  Fate and Tribes of the East too. In the expansions the local network lobbies, the name
  box and the duel's create form are native as well, and so is Hammers of Fate's
  hot-seat duel. The duel view fits an iPhone's screen.
- **Touch-friendly battle in Hammers of Fate and Tribes of the East:** tap an enemy, then
  the cell to strike from, as in the base game.
- **Split a stack with a finger:** drag a stack and hold it still; a ring counts down,
  and the drop opens the game's split window.
- **iPhone and iPad:** pulling down Control Center or Notification Center only pauses the
  sound; the game no longer saves its settings and stops drawing each time. The log of
  the run before stays in the app's *Logs* folder in Files.
- **ubi-gs:** the login sends a token, never your password. A mistyped password is
  refused instead of making a new account, the native login form takes only the
  characters the game's own fields take, and long strings from a server can no longer
  overrun the game's buffers.
- **Mouse:** the wheel zooms without bouncing, and right- and middle-button drags work.
- **Wide screens:** a dragged creature's icon starts under the cursor, the turn and
  saving messages are centred, and Hammers of Fate's damage hint in battle sits under the
  cursor again.
- **Linux:** builds for 64-bit ARM too, and Vulkan no longer hangs when the GPU falls
  behind. Build it yourself for now.
- **For developers:** the iOS build works with Xcode 27.2.

## 0.1-playable-344 (2026-10-29)

- **Install from GOG.com.** *Install from GOG…* opens a GOG.com panel: sign in on GOG's
  own page, and the app downloads the games you own straight onto the device, in English
  or Russian, and checks every file. No installer files, no Files app, no copying
  gigabytes to the phone. A stopped download resumes where it stopped, also after the app
  was closed. Installer files still work: *Use installer files…* in the same panel.
- **Hammers of Fate with the English game on iPhone and iPad:** full screen instead of
  4:3, and *Options* works (the English release lacks the settings file the expansion
  reads).
- **Hammers of Fate, native menus:** *Options* in the main menu opens again instead of
  leaving an empty screen.
- **Online play through ubi-gs.** *Multi Player → Ubi.com* asks for a community server
  standing in for Ubisoft's closed one (it suggests `ubigs.wayofharm.com`), logs in,
  joins the lobby's channels, and creates and joins games there. On iPhone its login,
  CD key, channels and lobby are native screens, in all three games. The server's
  operator sees the CD key and password you type: any CD key works, so don't use your
  real one.
- **Linux:** the three games build, run and package on x86-64 Linux, with Vulkan and the
  native launcher. Build it yourself for now.

## 0.1-playable-286 (2026-10-28)

- **Local network games.** *Multiplayer → Local Network* works: copies of the game on
  one network find each other's games, join them and play. Checked with a Mac hosting
  and an iPad joining a match; two copies on one Mac see each other too. On iPad and
  iPhone the app asks once for access to the local network.
- **Native menus on iPhone.** The main menu, profiles, campaigns, Load and Save, Options,
  duels, custom and hot-seat games, the in-game menu and the game's questions are drawn
  as native screens, built from the game's own pictures, words and frames. On by default
  on iPhone; on iPad, choose *Menus → For the screen* in the launcher's settings.
- **Foldable iPhone:** the game no longer falls back to 1024x768 after a screen lock or
  an app switch.
- **For developers:** development now happens in this repository, through pull requests
  that CI checks. `pip install -r kit/requirements-dev.txt` works again, on Python 3.12
  to 3.14.

## 0.1-playable-247 (2026-10-26)

- Battle stack counters stay outside the interface bounds on wide screens.
- The launcher's settings fit the window.
- iPad and iPhone: an unsigned IPA for sideloading, added to the release on 2026-10-27
  (its version reads 249).

## 0.1-playable-243 (2026-10-26)

- The first ready-made Mac build: Heroes V, Hammers of Fate and Tribes of the East in one
  app, installed from your own GOG offline installers.
