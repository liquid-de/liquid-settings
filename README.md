# Liquid Settings

A System Settings app for KDE Plasma 6 that looks and works like macOS System Settings:
a translucent sidebar with your account, search and coloured icon tiles, and a content pane of
rounded cards where every change applies immediately. It covers the macOS basics plus things a
Plasma desktop needs (KWin, Plymouth, systemd user services, Liquid Shell's dock and glass).

The window draws its own chrome the way macOS Tahoe does: the section list scrolls up under a
frosted liquid-glass search field, the back/forward buttons share one glass pill beside the
page title, and the traffic lights come from the window decoration's Aurorae theme (LDE's
LiquidGlass buttons when the decoration isn't an Aurorae theme), so they look like your other
title bars' buttons, placed as in macOS System Settings. With Reduce Transparency on, the glass becomes plain opaque pills.

Sections are modular: each one is a single `.cpp` file in the tree, or a plugin `.so`
that anyone can ship.

## Sections

| Group | Section | What it sets |
|---|---|---|
| Account | **Users & Accounts** (header) | Full name, picture, automatic login (AccountsService); password via `passwd` · other users: add, delete (keeping or removing the home folder), Standard/Admin, reset password (`pkexec passwd`) |
| Connectivity | **Wi-Fi** | On/off, known/other networks, join, details (IP, router, DNS, signal), auto-join, metered, forget |
| | **Bluetooth** | Power, paired devices (connect, disconnect, forget, battery), nearby devices (pair) |
| | **Network** | Internet status, Ethernet details, VPN/WireGuard on/off |
| | **TideDrop** | Shared clipboard with your other devices ([tidedropd](https://github.com/liquid-de/tidedrop)): set up or join, what's shared automatically, devices (Add Device QR code, remove), download folder, server, leave |
| Notifications | **Notifications** | Do Not Disturb (with timers and automatic triggers), pop-up position/time, per-app settings |
| | **Sound** | Output/input device and volume, alert volume and sound theme, volume feedback, >100 % |
| System | **General** | About (hardware, OS, KDE versions, computer name) · Storage (how full each disk is, with a breakdown of the home disk; empty the Trash, delete app caches unused for a month, remove older package versions with paccache, review unneeded packages in a terminal) · Software Update (arch-update: installs repo, AUR and Flatpak updates in the app with live per-package status) · Date & Time (time zone, network time, set the clock; via timedated) · Language & Region (preferred languages, region, per-format overrides, 24-hour time; installs missing locales with a password) · Login Items & Services (autostart + systemd user units) · Default Apps · Boot Splash (Plymouth) |
| | **Energy** | Turn off / dim the screen and sleep when inactive, screen-off delay when locked, power button, sleep mode, power mode (power-profiles-daemon); battery settings on laptops |
| | **Lock Screen** | Lock when inactive, after waking and at login, password grace time |
| | **Accessibility** | Zoom and magnifying glass, invert colours, colour filters, shake to find the pointer, sticky/slow/bounce keys, mouse keys, screen flash for alerts, screen reader (with Orca) |
| Desktop | **Appearance** | Light/Dark/Auto, global themes, accent colour, colour scheme, Plasma/app style, icons, cursor, fonts (general, fixed width, small, toolbar, menu, window title), font rendering (anti-aliasing, hinting, sub-pixel), animation speed, transparency |
| | **Desktop & Dock** | Liquid Dock autostart/restart, auto-hide, fill-on-maximize, hot corners |
| | **Tray Icons** | Liquid Shell top bar tray icons: white or full colour, idle apps, left-click action, per-app hide and order |
| | **Liquid Glass** | The `liquidglass` KWin effect: shape, material, motion, tint, live preview |
| | **Displays** | Resolution, refresh rate, scale, rotation, main display, brightness, VRR/HDR/WCG, drag-to-arrange (snaps edge to edge); risky changes revert after 15 s unless kept · Night Light (schedule, warmth with live preview, sunset/sunrise or custom times) |
| | **Wallpaper** | Desktop wallpaper from installed packs and your folders, fill mode, lock screen |
| Windows | **Window Management** | Virtual desktops, title-bar double-click, placement, focus, snapping & tiling, decoration theme, button side, border size, Xwayland scaling · Desktop Effects (on/off, and each effect's own settings behind its › button) · Window Rules |
| Input | **Keyboard** | Key repeat, NumLock, input sources (XKB layouts), layout switching, Caps Lock and Compose keys · Keyboard Shortcuts (every global shortcut from kglobalaccel, per app or searched across all: record, clear, reset to default; conflicts offer to take the shortcut over) |
| | **Mouse** / **Trackpad** | Tracking speed, acceleration, natural scrolling, left-handed, tap to click, secondary click, scroll speed (per device, via KWin) |

Pages hide themselves when there is nothing to set (no Wi-Fi hardware, no trackpad, Liquid Shell
not installed, TideDrop not installed).

Software Update runs `pkexec pacman -Syu`, then `yay` (with
`--sudo pkexec`), then `flatpak update`, and updates arch-update's state files afterwards just as
arch-update does, so the tray and the Liquid Shell top bar agree. One failing package doesn't
stop the rest: broken clones in yay's cache are re-cloned, a clone git can't pull (e.g. history
rewritten on the AUR) is deleted and cloned fresh, an AUR package whose build files still can't
be fetched (or that failed on the network) is skipped and the other AUR updates are retried,
and Flatpak updates still run
when the pacman upgrade fails (AUR builds are skipped then). Packages that didn't install stay
in the update list. "Update in Terminal" still
runs the full interactive arch-update (news, orphans, pacnew files, services to restart).

The app never handles passwords. Wi-Fi passwords are asked for by Plasma's network agent,
Bluetooth pairing codes by Plasma's Bluetooth agent, and admin actions (hostname, Plymouth,
user settings) by polkit.

## Build and install

Needs Qt ≥ 6.7 and KDE Frameworks 6 (CoreAddons, I18n, Config, ConfigWidgets, ColorScheme,
IconThemes, WindowSystem, DBusAddons, Service, KIO, Solid, NetworkManagerQt, BluezQt), plus
PulseAudioQt and libkscreen (KF6Screen). On Arch/CachyOS these all come with a Plasma install;
for building you also need `extra-cmake-modules` and `qt6-shadertools`.

```sh
cmake -B build -G Ninja -DCMAKE_INSTALL_PREFIX=/usr -DBUILD_TESTING=ON
cmake --build build
ctest --test-dir build
sudo cmake --install build
```

Run it from the build tree with `build/bin/liquid-settings`.

Installing also adds `/usr/lib/liquid-settings/liquid-settings-localegen` and its polkit action
(`org.kde.liquidsettings.localegen`). Language & Region uses them to enable a region format in
`/etc/locale.gen` and run `locale-gen` when you pick one that isn't installed yet. The helper only
accepts names listed as UTF-8 in `/usr/share/i18n/SUPPORTED`. Without the install, the page still
works for formats you already have.

### Command line

```sh
liquid-settings                  # opens the last page
liquid-settings appearance       # a page…
liquid-settings general/about    # …or a sub-page
liquid-settings --list           # every page and sub-page id
liquid-settings --search dock    # open with a search
liquid-settings general/software-update --action update   # open and start installing updates
```

Only one window ever runs. Launching again with a page id switches the existing window to that
page, so other apps and Liquid Shell's top bar can deep-link into it.

## Adding a section

A section is a `SettingsPage` (a scrolling content pane) plus a `PageInfo` (what the sidebar and
search need without creating the page). Create `src/pages/<id>/<id>.cpp`:

```cpp
#include "binding.h"
#include "controls.h"
#include "registry.h"

#include <KLocalizedString>

class PowerPage : public SettingsPage
{
public:
    explicit PowerPage(QWidget *parent)
        : SettingsPage(parent)
    {
        Card *card = addCard(i18n("Battery"));
        auto *dim = card->addSwitch(i18n("Dim the screen on battery"));
        // Reads the key now, writes it (and runs the reload) whenever the user flips it.
        // (Illustrative key; check the real one in the program's own settings code.)
        Binding::bind(dim, Cfg{"powerdevilrc", "Battery/Display", "DimDisplayWhenIdle", true});
        addStretch();
    }
};

LIQUID_SETTINGS_PAGE(PowerPage, [] {
    PageInfo i;
    i.id = QStringLiteral("power");
    i.name = i18n("Battery");
    i.icon = QStringLiteral("battery-full");   // monochrome icon, drawn white…
    i.tint = QColor(52, 199, 89);              // …on a tile of this colour
    i.category = Category::System;
    i.order = 20;
    i.keywords = {i18n("Power"), i18n("Energy")};
    return i;
})
```

Then add the file to the `PAGES` list in `src/pages/CMakeLists.txt`. That's it: the page
appears in the sidebar and in search, and opens with `liquid-settings power`.

What's available to pages:

- **Layout** (`page.h`): `addCard(heading, footnote)`, `addHeading`, `addFootnote`,
  `addHero(icon, tint, title, text)`, `addWidget`, `addStretch`. Override `activated()` to
  refresh when the page is shown or the window is focused again.
- **Sub-pages**: list them in `PageInfo::subPages` so search finds them, override
  `createSubPage(id)`, and call `openSubPage(id)` from a row. They get back/forward and deep
  links (`power/details`) for free.
- **Controls** (`controls.h`): `Card` rows (`addSwitch`, `addPopup`, `addSlider`, `addNavRow`,
  `addInfo`, `addRow`) and the macOS-style `Switch`, `PopupButton`, `SegmentedControl`,
  `Slider`, `ColorDots`, `ThumbnailPicker` and `IconTile`. The "user changed this" signals
  (`toggled` by click, `activated`, `changed`) never fire from the setters, so loading state
  never writes it back.
- **Config** (`binding.h`): `Cfg{file, group, key, default}` (nested groups as `"A/B"`) and
  `Binding::bind(control, cfg, reload)` for switches, sliders (with a scale), pop-ups,
  segmented controls, thumbnail pickers and line edits. Reloads: `Reloads::kwin()`,
  `Reloads::effect(name)`, `Reloads::globalSettings(type)`, `Reloads::debounced(r, ms)` or any
  lambda.
- **System** (`system.h`): async D-Bus calls and properties, running programs, opening a
  terminal, KWin effect load/unload, Plasma shell scripts.

Rule of thumb: a page must not write anything just by being opened. `pagesmoketest` opens every
page and sub-page and fails if a config file changes.

## Writing a plugin

Plugins use the same API and are loaded from `<plugindir>/liquidsettings/`. The JSON metadata
carries what the sidebar and search need, so the library is only loaded when its page is
opened. If a plugin has the same id as a built-in page, the plugin replaces it. That way
Liquid Shell could ship its own Dock pane later.

`plugins/example` is a complete one. It is built with the tests (`-DBUILD_TESTING=ON`) and never
installed:

```cpp
class HelloPage : public SettingsPage
{
    Q_OBJECT
public:
    HelloPage(QObject *parent, const KPluginMetaData &, const QVariantList &)
        : SettingsPage(qobject_cast<QWidget *>(parent)) { … }
};
K_PLUGIN_CLASS_WITH_JSON(HelloPage, "hello.json")
```

```json
{
    "KPlugin": { "Id": "hello", "Name": "Hello", "Icon": "face-smile" },
    "LiquidSettings": {
        "Id": "hello", "Tint": "#ff9500", "Category": "Other", "Order": 0,
        "Keywords": ["Example"],
        "SubPages": [{ "Id": "details", "Name": "Details", "Icon": "help-about" }]
    }
}
```

Categories: `Account`, `Connectivity`, `Notifications`, `System`, `Desktop`, `Windows`,
`Input`, `Other`.

Icons: pages, sub-pages, rows and heroes name their icon like a freedesktop icon
(`face-smile`, `help-about`). Liquid Settings bundles a library of macOS-style glyphs for these
in `src/core/theme/glyphs/`, drawn white on the tile's tint, so tiles look the same whatever
icon theme is installed. Pick a name from that folder when you can. Any other name falls back
to Breeze's monochrome icon, or the active theme's, which looks smaller on the tile.
`Icons::hasTileGlyph(name)` (`theme/icons.h`) tells you whether a name is bundled.

Out of tree:

```cmake
find_package(LiquidSettings REQUIRED)
kcoreaddons_add_plugin(myplugin SOURCES mypage.cpp INSTALL_NAMESPACE "liquidsettings")
target_link_libraries(myplugin PRIVATE LiquidSettings::Core KF6::I18n)
```

To try a plugin without installing it:

```sh
LIQUID_SETTINGS_PLUGIN_PATH=build/plugins/example/liquidsettings build/bin/liquid-settings hello
```

## Tests

`ctest --test-dir build` (configure with `-DBUILD_TESTING=ON`). The tests run offscreen with
Qt's test-mode config directory, so they never touch your real settings:

- `registrytest`: ids are unique, metadata is complete, every page and sub-page icon has a
  bundled glyph, and the example plugin loads.
- `bindingtest`: controls round-trip to a config file, with nothing written on load.
- `pagesmoketest`: every page and sub-page opens without writing config.
- `searchtest`: keywords find the right pages ("dark" → Appearance, "plymouth" → Boot Splash…).
- `navigationtest`: back/forward history, sub-page caching and deep links.
- `updaterunnertest`: pacman/AUR output is parsed into the right per-package states.
- `arrangementtest`: dragging a display snaps it edge to edge without overlaps.
- `helperstest`: Energy's durations, Date & Time's time-zone labels, and Storage's size parsing,
  disk filter and old-cache cleanup (on a temporary folder), and Keyboard Shortcuts' search,
  default checks and key editing.
- `fontconfigtest`: font rendering edits only its own rules in a real `fonts.conf` and leaves the
  rest byte for byte; an empty or missing file becomes a valid one.
- `regiontest`: locale lists, the 24-hour format mapping (en_US ↔ en_GB), and the locale helper
  rejecting names that aren't supported (`--dry-run`).

## TODO

Not in this version yet:

- **Battery**: low-battery profile, lid action and charge limits (laptops only; this was built
  on a desktop, so only the AC and Battery screen/sleep settings are there)
- **Input Method**: fcitx5 / IBus and the Wayland virtual keyboard
- **Privacy & Security**: firewall (ufw/firewalld), location, camera/microphone indicators
- **Printers**: CUPS printers and default paper size
- **Login screen**: plasma-login / SDDM theme and options
- **Focus**: Do Not Disturb schedules and per-focus app rules
- **Game Controllers**: gamepad test and mapping
- **Sharing**: KDE Connect, remote desktop (KRdp), file sharing
- **Software Update**: Arch news before updating, pacnew/orphan handling in the app
- **Wi-Fi**: hotspot, hidden networks, enterprise (802.1X) sign-in inside the app
- **Liquid Dock**: magnification and position (icon size is done). The dock doesn't read these
  settings yet, so they need support in liquid-shell first.

## License

GPL-3.0-or-later. The window chrome and glass toolbar come from the scouter file manager.
