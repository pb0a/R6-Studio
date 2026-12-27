# How R6 Studio works

Notes for people who want to read, build or change the code. What the app is and where to download it: [README](../README.md).

- **Run:** `release\R6 STUDIO.exe` — one file, no installer, nothing else needed (see *Single-file EXE* below). The same app as a plain portable folder: `release\R6 STUDIO (portable folder)\R6Studio.exe`.
- **Build:** `powershell -ExecutionPolicy Bypass -File build.ps1 -Release` (builds, runs the test suite, creates `release\` with the single EXE, the portable folder and a zip). `-Deploy` only creates the portable folder in `dist\R6 STUDIO`.

## Features

| Page | What it does |
|---|---|
| **Home** | Your sensitivity as one number (cm of mouse for a full turn), your values and scopes with their cm, FOV and resolution, your accounts, pros who turn about as far, and your last change with **Undo**. **Edit values** and **FOV and resolution** apply straight away. |
| **Sensitivity** | *Faster or slower*: one slider (or an exact percentage), cm before and after, the values that change, other ways to the same result. *Multiplier*: another slider, another DPI, a set distance or a measured correction. **Apply** writes to the ticked accounts at once. |
| **Best settings** | One sortable list of 46 pros, 53 content creators and the players you add, with your own row in between. **Use in my game** or **Copy to my presets**. Nothing in this list can be changed, except players you added yourself. |
| **Presets** | Your own saved settings: create, edit, duplicate, delete, favourite, search, sort. **Import** reads INI, JSON, `.r6preset` and plain text; **Export** writes one or all. A preset made from a whole `GameSettings.ini` keeps the other settings too. |
| **Game files** | *Import*: drop a `GameSettings.ini`, see only what is different, pick settings and accounts, apply. *Edit*: search, filter, change values with validation, explanations for verified keys. *Compare*: any two accounts, backups or files. *Backups*: put back, compare, delete, back up now. |
| **Community** | Settings other players posted, newest first, updating by itself. Use them, or copy them to your presets. |
| **Recommended buys** | Gear other players recommend, with a picture, a link and a search. |
| **Appearance** | 20 built-in themes (Black and white is the default; also Viper, Midnight, Luxury, Crimson, Arctic, Emerald, Purple Haze, Minimal, Ocean, Sunset, Rose, Cyber, Forest, Royal, Lavender, Mint, Amber Night, Navy, Daylight), 26 highlight colours in 3 shades, 24 colours to change one by one, your own saved themes, a background picture (PNG/JPG/JPEG/WEBP) with strength, blur, dimming, size and position, a corner slider from 1 (square, the default) to 100 (round), and animations. **Reset appearance** puts the whole page back to normal and keeps your saved themes. |
| **Settings** | *General* (start page, messages, saving and copying, shortcuts, `.r6preset` files), *Game folders*, *Backups and data*. |
| **Updates** | The version, **Look for updates**, and going back to earlier ones. |
| **?** | Who made it, and their links. |

Navigation is the row of tabs along the bottom (Ctrl+1 to Ctrl+9, F5 = scan again).

## Configuration-file safety

Every write (imports, editor saves, presets, generated sensitivities) goes through one transactional pipeline (`src/core/ini/ApplyEngine.cpp`):

1. **Plan (read-only):** validate each target (must be a regular `GameSettings.ini`, not a link, never inside a game installation, readable, not an online-only OneDrive placeholder), compute the merged content and a per-setting change list. Only keys present in the source change; comments, ordering, spacing, encoding and unknown entries are preserved byte-for-byte.
2. **Confirm:** where the page itself does not already show the change, a preview does: it lists every file and every change and lets you untick files, settings or whole categories. PC-specific values (`[GENERAL] Version`, `[HARDWARE_INFO]`, `[READ_ONLY]`, `GPU*`) are excluded by default, and by default no new keys are added to files that don't already have them.
3. **Execute:** re-check that no file changed since the preview → check that Windows allows each file to be replaced (in use by the game, access denied, Windows Security *Controlled folder access*, disk full… are reported in plain words and nothing is changed) → verified byte-exact backup of every target → journal → atomic write (temp file + rename) → read-back verification. If any file fails, every file already written is rolled back. If the app is killed mid-way, the journal offers to restore the originals on the next start.

**What is protected:** a folder counts as a game installation only if it contains the game executable (`RainbowSix*.exe`) or its `.forge` data; every parent folder of a target is checked, detected or not, and nothing inside an installation is ever written. Your settings folder (`Documents\My Games\Rainbow Six - Siege`, for any user, OneDrive or redirected Documents) is not a game installation: *Locate game* refuses it, a game-folder setting that points at it (possible in 1.0) is cleared on start, and if some registered game folder is not an installation, the only files allowed inside it are validated settings files (`...\My Games\Rainbow Six - Siege\<profile>\GameSettings.ini` with Siege content).

Backups are listed in Game files › Backups; restoring first backs up the current file, so a restore can also be undone.

## Sensitivity maths and sources

- **Hipfire (Ubisoft, *FOV and Input Sensitivity*):** `yaw = input × (MouseSensitivityMultiplierUnit × MouseYawSensitivity)`, same for pitch. Sliders 1–100, default 50; multiplier default 0.02 (50 × 0.02 = 1.0 neutral). Turn speed ∝ DPI × slider × multiplier.
- **cm/360 (estimate):** `914.4 / (DPI × slider × (multiplier / 0.02) × 0.00572958)`. The constant is the community-measured rotation rate; Ubisoft does not publish one. Every *relative* result (percent changes, multiplier conversions, the generator) follows from Ubisoft's formula alone.
- **ADS:** applied on top of hipfire; neutral 50 (or `1 / XFactorAiming`). The scopes of the current game and their keys: 1.0x = `ADSMouseSensitivity1x`, 2.5x = `2xHalf`, 3.5x = `4x`, 5.0x = `5x`, 8.0x = `8x` (8x replaced 12x on Kali's rifle in Y11S3, Ubisoft's designer's notes). `1xHalf`, `2x`, `3x` and `12x` are still in the files, but no scope uses them: they are not shown and never changed. Values saved under old names (`4x`, `12x`, `3xHalf`) are read as 3.5x and 8.0x, unless the new name is there too.
- **ADS cm/360 (estimate):** `hipfire cm/360 / (slider × ADSMouseMultiplierUnit × tan(k × FOV / 2) / tan(FOV / 2))`, Ubisoft's Y5S3 model, with k = 0.90, 0.42, 0.30 and 0.22 for 1.0x to 5.0x (checked against senscalc.org). For 8.0x no k is published; 0.1375 follows the 1.1 / magnification of 5.0x and 12.0x. The picture is never wider than 150°.
- **Screen:** `[DISPLAY_SETTINGS]` `DefaultFOV` (vertical), `ResolutionWidth`, `ResolutionHeight`, `WindowMode` (0 fullscreen, 1 window, 2 borderless) and `AspectRatio` (0 screen, 1 resolution, then 5:4, 4:3, 3:2, 16:10, 5:3, 16:9, 19:10, 21:9), see `src/core/ini/ScreenSettings`. Siege reads them when it starts, writes them when it closes, and only uses the resolution in fullscreen. That is why `ApplyDialog` offers fullscreen with a new resolution, and why changes confirmed while Siege is open wait until it closes (`WaitingChanges`). For tests, `R6STUDIO_SIMULATE_SIEGE=<file>` makes Siege count as open while that file exists.
- **Measured correction:** Ubisoft's 2019 example multiplies by desired ÷ measured distance; a longer measured 360 means the sensitivity is too *low*, so R6 STUDIO uses measured ÷ desired. Ubisoft's conversion step (0.1936 / 50 = 0.003872) is validated in the app and in the tests.

### Known limitation: `MouseSensitivity` in current files

Current `GameSettings.ini` files (`[GENERAL] Version=2`) also contain `MouseSensitivity` next to `MouseYawSensitivity` / `MousePitchSensitivity`. Ubisoft has not documented how it combines with them, so R6 STUDIO shows it, preserves it and never changes it. Generated changes scale the multiplier and sliders, so the reported percentage is still exact. cm/360 for such files is an estimate: confirm with an in-game 360.

## Who can be changed

`ProPlayer::canEdit()` is true only for players the user added. Pros, content creators and recommended settings are read-only in `ProDatabase` and in the interface; the way to change one is **Copy to my presets**.

| Folder | Contents |
|---|---|
| `data\creators\` (next to `R6Studio.exe`, shipped) | content creators, see `README.md` in that folder |
| `data\recommended\` (shipped) | recommended settings, **empty in this build** |
| `%APPDATA%\R6 STUDIO\profiles\players\` | players you added in the app (`profiles\friends\` from older versions is still read) |

Accepted files: `GameSettings.ini` (or any INI / CFG / TXT with sensitivity values) and R6 STUDIO JSON. A value that a file does not hold is shown as unknown, never guessed.

## Pro database

`data/pro_players/pro_players.json` (also embedded in the exe, used only if the data folder is missing). Each entry has `verification` (`sourced` / `unverified`; user entries are `community`), source name + URL, retrieval and last-verified dates. `null` = the source did not show the value (displayed as "?"). Bundled entries whose published multiplier gives an implausible cm/360 (outside 5–150 cm) have it left unknown, with a note saying what the source listed. Added or imported profiles with such values are flagged "Check values".

**Adding players without rebuilding:** drop another `*.json` with the same format into `dist\R6 STUDIO\data\pro_players\`, or use *Add player* / *Import* in the app (stored as community entries).

`tools/build_pro_db.py` regenerates the bundled file from the transcribed tables.

## Data storage

User data lives in `%APPDATA%\R6 STUDIO` (outside the program folder, so updates never touch it): `settings.json` (including your saved themes), `presets.json`, `backups.json` + `backups\`, `pro_players\community_players.json`, `profiles\` (players you added, recommended, overrides), `backgrounds\`, `journal\`, `cache\`. Settings from 1.0 load unchanged; 1.0 community players appear under *Community*. *Reset settings* keeps presets, backups, profiles and saved themes.

## Community and Recommended buys

Players share their settings (**Community**) and recommend gear (**Recommended buys**) with just a username; there is no sign-in. The server is `updateUrl` from `release.json`, or `onlineServer` in `settings.json` if set (development). No posts are requested until one of the tabs is opened, and while it is open the app asks every 5 seconds whether anything changed.

- `CommunityClient` (`src/core/online`) talks to the server and keeps a picture cache of about 10 MB. `FeedPage` is the shared list; `CommunityPage` and `BuysPage` add their cards and forms.
- The first post makes a random key in `%APPDATA%\R6 STUDIO\community.json`. It owns the username and lets this PC delete its own posts. Nobody can change a post; the server enforces it.
- Only settings others can use are sent: no comments, hardware details or server region. Pictures are scaled down and lose their camera data first.
- Moderators can delete any post from the "..." menu.

The older Discord sign-in and preset sync (`OnlineSession`, `LibrarySync`) are still in `src/core/online` but no longer have a screen.

The server itself is not part of this repository.

## What the app tells its maker

`AppClient` (`src/core/online`) tells the server every 2 minutes that this copy is open. It sends a random id made only for this, the app's version and, if this PC posted in Community or Recommended buys, the key of that username. *Settings > Let Boa see this* turns it off. It also picks up new players and the news line on Home.

## Account names

Siege names each settings folder after the account's Ubisoft ID. `AccountNames` (`src/core/online`) asks `https://fatassboa.com/api/player-stats` for the names, 3 seconds after the start at the earliest and never on the way to the first window, and keeps them in `%APPDATA%\R6 STUDIO\account-names.json`. The site can answer with an outdated name first, so a search is repeated once, half a minute later or at the next start. After that nothing is asked until a new account shows up; then all are asked again. Accounts without a name are tried again after a week and show as *Account 19* until then, also when the site can't be reached. A name the user typed always wins. *Settings > Find account names* turns it off.

## Updates (signed, with rollback)

The app looks for a new version on the update server at every start and every 4 hours, downloads it in the background and uses it from the next start. The *Updates* tab shows the version, looks again when opened, has a switch to turn this off, and lists the earlier versions. Only releases signed with the R6 STUDIO release key are installed. The update server is built in from `release.json` (`updateUrl`).

- **Signing happens on the release PC, not the server.** `build\tools\r6sign.exe` (built by `build.ps1 -Release`) creates an ECDSA P-256 key inside Windows' key storage as **non-exportable**: it never exists as a file and cannot be copied out. The server only hosts the signed manifest and the file. A hacked server cannot make the app install anything else.
- **The app checks before installing.** It is built with the public key (`-DR6_UPDATE_PUBLIC_KEYS=<base64>`, several keys can be listed, separated by commas). It verifies the signature with Windows CNG and refuses:
  - a manifest that is not newer than the running version;
  - an expired manifest (`build.ps1` signs for 730 days);
  - a manifest older than one already seen, so an old release can't be replayed;
  - a download URL that is not `https://`;
  - a download that does not match the signed size and SHA-256.
- **Installing:** the new `R6 STUDIO.exe` replaces the old one, which is kept as `R6 STUDIO.exe.previous`, and *Restart now* starts the new version.
- **Automatic rollback:** the launcher counts starts of the new version until the app has run for 8 seconds and confirms it works. If the new version crashes twice, or fails to confirm three times, the launcher restores the previous version, keeps the failed one as `R6 STUDIO.exe.failed`, and the app explains what happened. 
- **Going back by hand:** the signed information also lists up to 20 earlier releases (`history`); their files stay on the server. *Go back* installs one of them and turns *Update by itself* off, because the app would update straight back. That also works for 1.4.0 and 1.5.0, which use the same setting. Taking the newest version again turns it back on. Without a connection only the version kept on the PC is offered.
- **Two version numbers:** people see `R6_SHOWN_VERSION` in `CMakeLists.txt`. `VERSION` is internal and rises with every release, because the updater compares it. Releases with the same shown number are told apart by their date.
- **Not covered:** the portable-folder build is updated by downloading the new version.

**Your own builds:** `release.json` holds the update address and the public key. A build made from it as it is will replace itself with the next official version. To stop that, empty `updateUrl` and `updateKeys`, or put in your own (`tools/r6sign` makes a key). `updateUrl` is also the address for Community and Recommended buys.

## Single-file EXE

`release\R6 STUDIO.exe` (about 13 MB) is a small static launcher with the complete portable app (Qt 6 libraries and plugins, MinGW runtime, data folder — 23 files, 33.5 MB) stored inside it, compressed with LZMS through the Windows Compression API. It needs nothing that Windows 10/11 does not already include.

- First start: shows a small progress window and unpacks once to `%LOCALAPPDATA%\R6 STUDIO\runtime\<build id>\` (into a temporary folder that is renamed into place only when complete; `%TEMP%` is used if `%LOCALAPPDATA%` is not writable), then starts the app. Later starts only check that folder (every file present with the right size) and start immediately; a damaged or partly deleted copy is unpacked again automatically.
- Command-line arguments and the working directory are passed through; the launcher waits for the app and returns its exit code. Shortcuts and the `.r6preset` association created from the app point at `R6 STUDIO.exe`, not at the unpacked copy.
- Folders of older builds are removed automatically; user data in `%APPDATA%\R6 STUDIO` is never touched by the launcher.
- Why not one statically linked binary? That would need Qt rebuilt from source as a static library (and the LGPL relinking obligations that come with static linking). The launcher gives the same one-file experience with the official Qt build.

The app ignores `QT_PLUGIN_PATH` / `QT_QPA_PLATFORM*` variables that other software sometimes sets globally (they would make Qt load foreign plugins and fail to start), uses its own letters (Sofia Sans, in `assets/fonts`, SIL Open Font License, built into the exe; Segoe UI is the fallback), and needs 64-bit Windows 10 version 1809 or later (a Qt 6 requirement). Siege does not have to be installed.

**Unsigned:** SmartScreen shows *Windows protected your PC* the first time (*More info > Run anyway*). On Windows 11 PCs with *Smart App Control* switched on, unsigned programs are blocked outright; only a paid code-signing certificate avoids that.

Tested with a clean environment: `PATH` reduced to `C:\Windows\System32;C:\Windows`, empty `APPDATA` / `LOCALAPPDATA` / `TEMP`, the EXE copied to an empty folder; all pages were opened and captured. Also tested: user and folder names with accents, Chinese characters and spaces; a PC without Siege (`--simulate-clean-pc`); broken `QT_*` variables; an unusable `%LOCALAPPDATA%` (falls back to `%TEMP%`); a deleted file in the unpacked copy (restored on the next start). Every DLL import of every shipped binary resolves either to a file in the package or to a standard Windows system DLL. Not tested: a separate, freshly installed Windows machine (Windows Sandbox is not available here).

## Performance

Measured with `R6Studio.exe --benchmark <file> --data-dir <dir>` (Release build, same machine, average of repeated runs):

| Operation | 1.0 | 1.1 |
|---|---|---|
| Startup to first paint | 1605 ms | 240 ms |
| Theme switch | 763–1137 ms | 20 ms (+ ~14 ms the first time each other tab is opened afterwards) |
| Accent colour change | ~784 ms | 24 ms |
| Card-opacity slider tick | ~767 ms | < 0.1 ms (one restyle after you stop dragging) |
| Set a 4K background image | 868 ms | 18 ms on the UI thread (decode + blur run in the background) |
| Background opacity / blur change | ~100 ms | 0.1 ms |
| Best settings full refresh | — | 5 ms |
| Tab switch (after first visit) | — | 3–7 ms |
| Widgets alive after visiting every tab | 2036 | 949 |
| Working set | 132 MB | 110 MB |

What changed: no application-wide style sheet (each page is styled on its own, hidden pages only when shown), pages and sub-views built on first use, painted card grids instead of ~25 widgets per card, cached and registry-updated icons, debounced sliders, background images decoded and composed off the UI thread, and the window shown before configuration discovery finishes.

## Command line

```
R6Studio.exe [file]                 open an .ini (INI import), .r6preset/.json/.txt (preset import) or image (background)
R6Studio.exe --data-dir <dir>       use another data folder (testing)
R6Studio.exe --theme <id>           start with a theme
R6Studio.exe --capture <dir>        save screenshots of every page and exit (development aid; never writes game files)
R6Studio.exe --benchmark <file>     time UI operations, write a report and exit (use with --data-dir)
R6Studio.exe --online               development: show Community and Updates without a built-in server
R6Studio.exe --simulate-clean-pc    testing: behave as on a PC without Siege (no game or configuration files detected)
```

## Project layout

```
src/core/      widget-free logic (unit tested): ini/, backup/, file_manager/, sensitivity/, multiplier/,
               pro_settings/, presets/, appearance/, settings/, utilities/
src/ui/        Qt Widgets: MainWindow, theme/ (ThemeManager, icon set), widgets/ (bottom tabs, figures such as
               the ring and the travel bars, animated stack, toasts, background renderer, drop zone, toggles), dialogs/, and one folder per tab
src/core/online/  optional online layer (r6online): sign-in, Credential Manager, API client, library sync
src/app/       AppContext (services + cross-page signals), splash screen, Windows integration
data/          pro player database, creators/, recommended/     assets/  the app icon, fonts/ (Sofia Sans, OFL)
resources/     app.ico + version info     tests/   Qt Test suite
launcher/      single-file launcher (launcher.cpp) and payload packer (packer.cpp)
tools/         release signing (r6sign), pro database builder
```

## Tests

`build\r6online_tests.exe` covers the online layer: PKCE (RFC 7636 test vector), the server-address policy, value ranges, the sync planner (every case, including conflicts and the mass-deletion guard), and the loopback receiver over a real socket. With a local development server (`DEV_FAKE_DISCORD=true`), `set R6_ONLINE_TEST_API=http://localhost:4000` also runs a live test: sign-in through the fake Discord page, Credential Manager persistence, token rotation, upload/delete/download sync and sign-out.

`build\r6studio_tests.exe` covers byte-exact INI round-trips (UTF-8, BOM, UTF-16, CRLF/LF), edits, validation, game-comment docs, discovery, APPLY TO ALL (backups, preservation of unknown keys, category filters, exclusions, only-existing-keys), rollback on failure, refusal of unsafe/read-only targets, change-after-preview detection, journal recovery, backup prune/persistence, sensitivity formulas, multiplier reference cases, generator determinism and direction, preset import (INI/JSON/text) and persistence, the pro database, friend/recommended folders (parsing, sidecars, overrides, add/delete, separation from the pro list), migration of 1.0 settings and community players, custom themes and accent colours, themes/style sheet, settings persistence and WEBP decoding.

R6 STUDIO is not affiliated with Ubisoft. It only edits your own `GameSettings.ini` files and never touches game executables or anti-cheat components.
