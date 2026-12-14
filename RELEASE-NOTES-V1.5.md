# ViceCityRich V1.5

Discord Rich Presence for Grand Theft Auto VI running under Vodka on Windows 10/11: your profile shows where you are in Leonida or your current mission, in the language selected in-game.

## New: official Discord game entry and Recent Activity

- ViceCityRich now uses Discord's official **Grand Theft Auto VI** game entry by default instead of the former shared ViceCityRich Discord application.
- Discord supplies the official game name and cover art, and sessions can appear in the profile **Activity** tab's Recent Activity history after you finish playing, like other detected games.
- Discord activity sharing must be enabled for Recent Activity to be recorded and visible. Check Discord **User Settings > Activity Privacy / Activity Sharing** and make sure activity sharing is on.
- Existing configurations are migrated automatically: asset keys from the former shared application are ignored when the official game entry is selected, so no manual config edit is required.
- A custom `client_id` and asset names in `config.ini` still work if you prefer your own Discord application.

### Artwork tradeoff

The Jason/Lucia small image from the former shared application is not shown with the official game entry, because those custom assets belong to a different Discord application. The official cover art takes priority in this release. Setting a custom `client_id` restores custom artwork, but that custom application may not be recorded in Recent Activity.

## Preserved from V1.4

- **Start with Windows**: silent tray watcher at Windows sign-in, with a localized tray toggle; disabling it is respected across launches and updates.
- **VODKA 0.7.1 compatibility** as reviewed for V1.4; keep ViceCityRich enabled on the launcher **Mods** page.
- One activity only: roaming place outside a mission, or **On a mission: name** during a mission, with no chapter.
- All 13 game languages, detected from the game and then Windows, with manual override in the tray menu.
- Manual **Check for updates** only: no startup check, no timer and no telemetry. Downloads are SHA-256 verified before installation.
- Lightweight background companion at below-normal priority; no code is injected into the game to launch it.

## Install / update

1. Download `GTA6RichPresence-V1.5.zip` and extract it anywhere, or use **Check for updates** from the tray menu of an earlier version.
2. Double-click `GTA6RichPresence.exe`. It detects your Vodka installation automatically and installs its plugin.
3. Open Discord, launch the game under Vodka, and play.
4. After quitting the game, open your Discord profile **Activity** tab to see Grand Theft Auto VI in Recent Activity.

**Requirements:** Windows 10 or 11, Discord desktop client (stable, Canary or PTB) with activity sharing enabled, GTA VI under Vodka. An existing ViceHook installation is kept as-is; the bundled copy is only installed when ViceHook is missing.

**Verification:** `SHA256SUMS.txt` is published with this release and included in the archive; the tray updater checks the archive against it automatically.

Fan-made tool, not affiliated with Rockstar Games, Take-Two Interactive or Discord.
