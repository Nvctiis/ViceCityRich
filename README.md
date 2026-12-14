# ViceCityRich

Discord Rich Presence for **Grand Theft Auto VI** running under Vodka on Windows 10/11.

Your Discord profile shows either where you are in Leonida or your current mission, along with whether you are playing as Jason or Lucia — in the language selected in-game.

> **Grand Theft Auto VI**
> Wandering around Vice City, Tennis Courts
>
> or, during a mission:
>
> On a mission: What's in the Bag?

## Install

1. Download the V1.5 release and extract it anywhere.
2. Double-click `GTA6RichPresence.exe`.
3. Open Discord, launch the game under Vodka, and play.

On first launch the program detects your game installation automatically — any drive, any folder — and installs its plugin. Detection checks, in order: your configured path, the running game process, the previously used path, the folder next to the executable, common user folders, then every fixed or removable drive. If nothing is found, it simply asks you to paste the game folder path once and remembers it.

It then runs in the background, with only an icon by the clock. Right-click that icon for status, language, logs, reinstall, update check, start-with-Windows, Medal priority, uninstall and quit.

From V1.4, the first normal launch enables **Start with Windows** for your Windows account. At sign-in the program starts silently in the notification area, waits at below-normal priority, and publishes the presence as soon as Discord and the game are ready — you no longer need to launch it before playing. Existing V1.3 users get the same one-time migration when V1.4 first runs (including through the tray updater). Turn it off any time from the tray menu; that choice is saved and later launches and updates will not turn it back on. No administrator rights are needed, and uninstalling removes the sign-in entry.

**Requirements:** Windows 10 or 11, Discord desktop client (stable, Canary or PTB), GTA VI under Vodka. An existing ViceHook installation is kept as-is; the bundled copy is only installed when ViceHook is missing.

## Good to know

- Works in all 13 game languages, detected automatically from the game, then Windows.
- Read-only: no menu, no Discord token, nothing written to the game.
- Start with Windows uses only the per-user `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` entry, pointing at the current executable with a silent `--background` flag. If you move the executable and launch it once from the new location while the option is on, the entry is repaired to the new path. It is a sign-in watcher, not a game hook: nothing is injected into the game to launch the companion.
- **Prioritize over Medal** is on by default and only does anything while `Medal.exe` is running. Discord RPC has no true priority flag for competing local activities, so ViceCityRich refreshes its unchanged activity every 20 seconds while you are in game, keeping it the most recently updated activity. Medal detection runs only in the below-normal-priority companion process, at most every 30 seconds; the game plugin is untouched. Turn it off from the tray menu if you prefer the normal refresh behaviour; that choice is saved. If Medal republishes its own activity more often, the display may still alternate. The reliable alternative is to disable **Promote my Medal profile using Rich Presence** in Medal Settings > Privacy & Security > Privacy & Visibility; recording and clipping remain available.
- Compatible with VODKA 0.7.1 as reviewed below; keep ViceCityRich enabled on the launcher **Mods** page and avoid duplicate `RichPresence.asi`/`ViceHook.dll` copies in an optional extra mods folder (`LARP_MODS_DIR`), because VODKA searches that folder first and can skip duplicate names.
- Updates are manual only: nothing is checked at startup and no telemetry is sent. Clicking **Check for updates** in the tray menu asks GitHub for the latest release; if a newer version exists, you confirm before anything is downloaded, the archive's SHA-256 is verified against the published `SHA256SUMS` (or the digest GitHub reports for the asset), the executable is replaced and the program restarts and reinstalls its plugin. `--update` does the same from a console.
- Logs are saved in `Documents\ViceCityRich`.
- Each Windows account gets its own configuration in `%LOCALAPPDATA%\GTA6RichPresence\config.ini`, created on first launch. No configuration is needed: the shared ViceCityRich Discord application and artwork are used by default, and you can set your own `client_id` and asset names there if you prefer. See `config.example.ini`.
- Useful options: `--background` runs silently in the notification area (the sign-in entry uses it), `--detect-game` prints the detected game folder, `--game-path <path>` forces a folder, `--install` and `--uninstall` manage the plugin, `--update` checks for a newer release.

## Build

```bash
./scripts/build-windows.sh
```

Requires Zig and Python 3. Output: `build/GTA6RichPresence.exe`.

## Licence

MIT — see [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md).

Fan-made tool, not affiliated with Rockstar Games, Take-Two Interactive or Discord.
