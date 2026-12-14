# ViceCityRich V1.4

Discord Rich Presence for Grand Theft Auto VI running under Vodka on Windows 10/11: your profile shows either where you are in Leonida or your current mission, and whether you are playing as Jason or Lucia, in the language selected in-game.

## New: starts with Windows, ready when the game starts

- **Start with Windows is enabled on the first normal V1.4 launch.** This includes existing V1.3 users: when V1.4 first runs, including after installing it through the tray **Check for updates** button, it enables the option once and saves `start_with_windows=on` in the per-user configuration.
- At Windows sign-in, ViceCityRich starts silently with only its icon near the clock. There is no console, no taskbar window and no notification. It waits at below-normal priority, connects to Discord when Discord is available, detects the game state when GTA VI starts under Vodka, and publishes the presence automatically. You no longer need to launch ViceCityRich before playing.
- The architecture is deliberately simple and honest: this is a **Windows sign-in watcher**, not a game launch hook. Nothing is injected into the game to start the companion, and no extra watcher process is installed. The already-running companion simply uses the existing lightweight state-file polling.
- Game already running when ViceCityRich starts, Discord starting later, game restarts and Discord restarts are all handled by the existing waiting/reconnection logic. A second launch still exits through the single-instance guard instead of creating a duplicate tray process.
- **Tray toggle:** right-click the GTA VI icon near the clock and use **Start with Windows**. The check mark reflects the actual per-user Windows Run entry for the current executable. Turning it off saves `start_with_windows=off`; later launches and updates respect that choice and do not re-enable it. Turning it back on saves `on` and recreates the entry.
- **Per-user only, no administrator rights:** the entry is `GTA6RichPresence` under `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`, with a quoted executable path and the silent `--background` flag. Each Windows account keeps its own preference and configuration.
- **Self-healing path:** if you move `GTA6RichPresence.exe` and launch it once from the new location while the option is on, the Run entry is rewritten to the new path. Manual updates replace the executable in place and relaunch it, so the existing entry keeps working; the relaunched V1.4 process also verifies/repairs it.
- **Uninstall removes it:** uninstalling from the tray menu or with `--uninstall` deletes the Windows sign-in entry before removing the plugin. Quitting from the tray menu only stops the current session; it does not disable start-with-Windows.
- The menu label and enabled/disabled notifications are localized in all 13 game languages, like the rest of the interface. `start_with_windows=on|off` can also be set in `%LOCALAPPDATA%\GTA6RichPresence\config.ini`; see `config.example.ini`.

## VODKA 0.7.1 compatibility review

- Reviewed the official `skuza-oss/vodka` V0.7.1 release notes and full changelog, plus the current README Mods section, on 14 December 2026. V0.7.1 is the latest official release at the time of this review.
- V0.7.1 focuses on particle rendering, shader preparation/frame pacing, texture streaming, water reflections, controls/launcher stability, Radeon work and an experimental Linux launcher. The changelog lists **no change** to ViceHook, its natives, the mission flow interface, Windows process names (`vodka.exe` / `vodka-launcher.exe`), the `mods` folder beside `vodka.exe`, or ASI loading that ViceCityRich relies on. No plugin or detection change was therefore needed for V0.7.1, and backward compatibility with the V0.7.0 layout is unchanged.
- Current VODKA documentation still says trusted `.dll` / `.asi` files go directly in the `mods` folder beside `vodka.exe`, the launcher **Mods** page refreshes the list, native mods and VISE are managed separately, an optional extra folder (`LARP_MODS_DIR`) is searched first, duplicate names can be skipped, and ViceHook manages nearby ASI files. ViceCityRich continues to install `RichPresence.asi` there and installs its bundled ViceHook only when ViceHook is missing; an existing ViceHook is kept as-is.
- Practical consequence: keep ViceCityRich/native mods enabled on the VODKA **Mods** page, close the game before switching mods on or off, and do not keep duplicate `RichPresence.asi` or `ViceHook.dll` copies in an extra mods folder. `LARP_NO_MODS=1` disables native mod loading in VODKA, so the presence plugin cannot load while it is set.
- Supported/tested status, stated precisely: ViceCityRich V1.4 is built and statically verified here, and its V0.7.1 compatibility is a **changelog/source-documentation review**, not a live Windows gameplay test. The sign-in behaviour and V0.7.1 in-game presence still need the one-run Windows test below. Older VODKA layouts already handled by the universal detection remain supported where their `mods`/ViceHook behaviour is the same.

## Preserved behaviour and performance

- One activity only: roaming shows the place, a mission shows **On a mission: <name>** (localized, for example **En mission : <nom>** in French), never both and never the chapter.
- Jason/Lucia are shown by the small image only, with the existing English hover text.
- Universal game detection, all 13 game languages, manual-only update check, no telemetry and no network access except the manual GitHub update flow are unchanged.
- The V1.1/V1.2 performance work remains in place: below-normal priority, infrequent mission-flow queries, file I/O off the game fiber, capped/buffered logs and throttled Discord updates. Waiting for the game remains a small state-file check every few seconds in the companion process, outside the game.

## Install / update

1. Download `GTA6RichPresence-V1.4.zip` and extract it anywhere.
2. Double-click `GTA6RichPresence.exe` once. It detects Vodka, installs/refreshes its plugin, enables Start with Windows and stays by the clock.
3. Open Discord and launch GTA VI under Vodka. On later Windows sign-ins, skip step 2: just open Discord and the game.

Already on V1.3? Use **Check for updates** in the tray menu, or replace the executable manually. Your configuration is kept; the first V1.4 run performs the one-time start-with-Windows migration unless a saved `start_with_windows=off` already exists. Restart the game after updating so the current plugin is loaded.

**Requirements:** Windows 10 or 11, Discord desktop client (stable, Canary or PTB), GTA VI under Vodka. An existing ViceHook installation is kept as-is; the bundled copy is only installed when ViceHook is missing.

**Verification:** `SHA256SUMS.txt` is published with this release and included in the archive; the tray updater checks the archive against it automatically.

Fan-made tool, not affiliated with Rockstar Games, Take-Two Interactive or Discord.
