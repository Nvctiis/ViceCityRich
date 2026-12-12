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

1. Download the latest release and extract it.
2. Double-click `GTA6RichPresence.exe`.
3. Open Discord, launch the game under Vodka, and play.

On first launch the program finds Vodka and installs its plugin automatically. It then runs in the background, with only an icon by the clock. Right-click that icon for status, language, logs, reinstall, uninstall and quit.

**Requirements:** Windows 10 or 11, Discord desktop client, GTA VI under Vodka.

## Good to know

- Works in all 13 game languages, detected automatically.
- Read-only: no menu, no Discord token, nothing written to the game.
- Logs are saved in `Documents\ViceCityRich`.
- No configuration needed. See `config.example.ini` only if you want to customise it.

## Build

```bash
./scripts/build-windows.sh
```

Requires Zig and Python 3. Output: `build/GTA6RichPresence.exe`.

## Licence

MIT — see [LICENSE](LICENSE) and [NOTICE.md](NOTICE.md).

Fan-made tool, not affiliated with Rockstar Games, Take-Two Interactive or Discord.
