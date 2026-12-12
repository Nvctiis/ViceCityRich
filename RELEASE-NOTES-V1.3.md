# ViceCityRich V1.3

Discord Rich Presence for Grand Theft Auto VI running under Vodka on Windows 10/11: your profile shows where you are in Leonida or your current mission, and whether you are playing as Jason or Lucia, in the language selected in-game.

## New: manual update check

- **Check for updates** in the tray menu (right-click the GTA VI icon near the clock), or `--update` from a console.
- Manual only: nothing is checked at startup, there is no timer and no telemetry. The only network requests happen after you click: one HTTPS call to the GitHub releases API for this repository, then — only if a newer version exists and you confirm — the release archive download.
- The downloaded archive is verified before anything is touched: its SHA-256 must match the `SHA256SUMS` file published with the release, or, when the release has none, the digest GitHub reports for the asset. If neither is available or the hash differs, nothing is installed.
- On success the running executable is renamed to `.old`, the new one takes its place, the program restarts, reinstalls its plugin into Vodka's `mods` folder, deletes the `.old` file and shows a confirmation. Any failure before the swap leaves your installation untouched, and a failed relaunch restores the previous executable.
- Menu entry, confirmation, progress and result messages are localized in all 13 game languages, like the rest of the interface.
- Restart the game after updating so the new plugin is loaded. If the game is running during the update, the plugin file is locked and will be refreshed on the next launch instead; the presence keeps working in the meantime.

## VODKA 0.7.0 compatibility

- Reviewed against the VODKA 0.7.0 changelog: nothing in that release changes the ViceHook natives, the flow interface or the `mods` loading this plugin relies on, so **the plugin is unchanged** and existing installations keep working.
- VODKA 0.7.0 adds native-mod and plugin management to its launcher (**Mods** page, with folder-conflict checks and per-mod disabling). ViceCityRich still installs `RichPresence.asi` (and ViceHook, only when missing) into the same `mods` folder, so it shows up there like any other mod; keep it enabled for the presence to work.
- If you roll VODKA back to a previous release from the launcher, ViceCityRich is unaffected: it only reads the state file its plugin writes.

## Performance work from V1.1 and V1.2 (included)

These releases targeted the micro-freezes some players reported after long sessions. The plugin runs on a game script fiber, so every recurring cost was audited and cut:

**V1.1**
- Mission changes are detected by reading a single guarded byte of the flow runner instead of running the full flow query, which makes the game format up to 5,000 active nodes. The full query now runs only on a mission transition or as a slow refresh.
- No heap allocation in the polling loop (fixed buffers instead of strings/vectors), and the mission-node lookup is a binary search over a sorted table.
- The state file is rewritten only when something meaningful changed, plus a slow heartbeat; mission logging records changes only and is capped.

**V1.2**
- Plugin polling relaxed from every 1 s to every 2 s; game-language refresh from 30 s to 5 minutes; full flow refresh from 15 s/30 s (mission/free roam) to 45 s/180 s, with backoff while the runner is still unknown and a 10 s minimum between queries.
- Character model is cached and re-read only when the player entity changes or every 30 s; the language native's existence is probed once.
- State writes: movement threshold raised from 40 m to 100 m (and skipped during missions), heartbeat relaxed from 10 s to 20 s, and all file I/O moved off the game fiber to a below-normal-priority worker thread.
- The companion process and its threads run at below-normal priority, resolve your place from a cache while you stay within 100 m, throttle Discord updates, and back off when Discord is unreachable — it should never compete with the game for CPU.

No frame-rate claim is made: these changes remove recurring work from the game's critical path, and the remaining footprint is a 2-second poll, one byte read, and a small file write on change.

## Install / update

1. Download `GTA6RichPresence-V1.3.zip` and extract it anywhere.
2. Double-click `GTA6RichPresence.exe`. On first launch it detects your Vodka installation automatically (any drive, any folder) and installs its plugin; if it cannot find it, it asks you to paste the folder path once and remembers it.
3. Open Discord, launch the game under Vodka, and play.

Already on V1.2 or earlier? Replace the executable with the new one (or just run it once) — your configuration in `%LOCALAPPDATA%\GTA6RichPresence\config.ini` is kept. From V1.3 onwards, future updates can be installed from the tray menu.

**Requirements:** Windows 10 or 11, Discord desktop client (stable, Canary or PTB), GTA VI under Vodka. An existing ViceHook installation is kept as-is; the bundled copy is only installed when ViceHook is missing.

**Verification:** `SHA256SUMS.txt` is published with this release and also included in the archive; the tray updater checks the archive against it automatically.

Fan-made tool, not affiliated with Rockstar Games, Take-Two Interactive or Discord.
