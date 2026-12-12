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

1. Download the V1.3 release and extract it anywhere.
2. Double-click `GTA6RichPresence.exe`.
3. Open Discord, launch the game under Vodka, and play.

On first launch the program detects your game installation automatically — any drive, any folder — and installs its plugin. Detection checks, in order: your configured path, the running game process, the previously used path, the folder next to the executable, common user folders, then every fixed or removable drive. If nothing is found, it simply asks you to paste the game folder path once and remembers it.

It then runs in the background, with only an icon by the clock. Right-click that icon for status, language, logs, reinstall, update check, uninstall and quit.

**Requirements:** Windows 10 or 11, Discord desktop client (stable, Canary or PTB), GTA VI under Vodka. An existing ViceHook installation is kept as-is; the bundled copy is only installed when ViceHook is missing.

## Good to know

- Works in all 13 game languages, detected automatically from the game, then Windows.
- Read-only: no menu, no Discord token, nothing written to the game.
- Updates are manual only: nothing is checked at startup and no telemetry is sent. Clicking **Check for updates** in the tray menu asks GitHub for the latest release; if a newer version exists, you confirm before anything is downloaded, the archive's SHA-256 is verified against the published `SHA256SUMS` (or the digest GitHub reports for the asset), the executable is replaced and the program restarts and reinstalls its plugin. `--update` does the same from a console.
- Logs are saved in `Documents\ViceCityRich`.
- Each Windows account gets its own configuration in `%LOCALAPPDATA%\GTA6RichPresence\config.ini`, created on first launch. No configuration is needed: the shared ViceCityRich Discord application and artwork are used by default, and you can set your own `client_id` and asset names there if you prefer. See `config.example.ini`.
- Useful options: `--detect-game` prints the detected game folder, `--game-path <path>` forces a folder, `--install` and `--uninstall` manage the plugin, `--update` checks for a newer release.

## Build

```bash
./scripts/build-windows.sh
```

Requires Zig and Python 3. Output: `build/GTA6RichPresence.exe`.

## Licence

MIT — see [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md).

Fan-made tool, not affiliated with Rockstar Games, Take-Two Interactive or Discord.
