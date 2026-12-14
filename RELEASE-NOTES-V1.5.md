# ViceCityRich V1.5

Discord Rich Presence for Grand Theft Auto VI running under Vodka on Windows 10/11: your profile shows where you are in Leonida or your current mission, and whether you are playing as Jason or Lucia, in the language selected in-game.

## New: Prioritize over Medal

- Medal can publish its own Discord activity while it records gameplay. When it does, the member list and profile can show Medal instead of Grand Theft Auto VI until Medal is closed.
- **Prioritize over Medal** is enabled by default. It is completely inert when Medal is closed: detection runs only in the below-normal-priority companion process, at most every 30 seconds, and the game plugin is not involved.
- While the game state is fresh, Discord is connected and `Medal.exe` is running, ViceCityRich resends its current unchanged activity every 20 seconds. That is the same minimum interval already used for changed activities; it never sends faster.
- When Medal is absent, the normal behaviour is preserved exactly: changed activities are sent at most every 20 seconds and an unchanged activity is refreshed only every 600 seconds.
- Medal starting or stopping during a session, Discord reconnecting, leaving and re-entering the game, and changing the toggle during play are all handled. The log records only transitions: priority mode on/off and Medal detected/no longer detected. There is no per-send log spam.
- Use the **Prioritize over Medal** check mark in the tray menu to turn the mode off or back on. The label and notifications are localized in all 13 game languages. The choice is saved as `prioritize_over_medal=on|off` in `%LOCALAPPDATA%\GTA6RichPresence\config.ini` and is respected across restarts and updates.

### Honest limitation

Discord RPC offers no documented priority flag for competing local activities, and activity type does not rank one application above another. In practice, the most recently updated activity is the one shown. This mode therefore refreshes ViceCityRich as the latest activity while Medal is running; it does not create a guaranteed priority. If Medal republishes its own activity more often than every 20 seconds, the displayed activity may alternate between Medal and Grand Theft Auto VI.

The reliable alternative is to turn off Medal's own profile promotion: in Medal, open **Settings > Privacy & Security > Privacy & Visibility** and disable **Promote my Medal profile using Rich Presence**. Recording and clipping remain available; only Medal's Discord promotion is disabled. You can leave ViceCityRich's priority mode on as well, or turn it off from the tray menu.

## Preserved from V1.4

- **Start with Windows** remains available and keeps its saved choice: ViceCityRich starts silently in the notification area at Windows sign-in, waits at below-normal priority, and publishes the presence as soon as Discord and the game are ready.
- Compatibility with VODKA 0.7.1 is unchanged. Keep ViceCityRich enabled on the launcher **Mods** page and avoid duplicate `RichPresence.asi`/`ViceHook.dll` copies in an optional extra mods folder (`LARP_MODS_DIR`), because VODKA searches that folder first and can skip duplicate names. `LARP_NO_MODS=1` prevents the plugin from loading.
- One activity only: roaming shows the place, a mission shows **On a mission: name** with no chapter and no place. Jason/Lucia remain image-only, with the localized presence in all 13 game languages.
- Updates remain manual only, with no telemetry and no network access except the manual GitHub update flow. The V1.1/V1.2 performance work remains in place: below-normal priority, infrequent mission-flow queries, file I/O off the game fiber, capped/buffered logs and throttled Discord updates.

## Install / update

1. Download `GTA6RichPresence-V1.5.zip` and extract it anywhere, or use **Check for updates** in the V1.4 tray menu.
2. Double-click `GTA6RichPresence.exe` if installing manually. On first launch it detects your Vodka installation automatically (any drive, any folder) and installs its plugin; if it cannot find it, it asks you to paste the folder path once and remembers it.
3. Open Discord, launch the game under Vodka, and play. Medal can stay open for recording.

Your existing configuration is kept. If `prioritize_over_medal` is not present yet, V1.5 enables it once and saves `prioritize_over_medal=on`; a saved `off` is never overridden by later launches or updates. Restart the game after updating so the current plugin is loaded.

**Requirements:** Windows 10 or 11, Discord desktop client (stable, Canary or PTB), GTA VI under Vodka. An existing ViceHook installation is kept as-is; the bundled copy is only installed when ViceHook is missing.

**Verification:** `SHA256SUMS.txt` is published with this release and also included in the archive; the tray updater checks the archive against it automatically.

Fan-made tool, not affiliated with Rockstar Games, Take-Two Interactive or Discord.
