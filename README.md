# That Remnant 2 Mod

An in-game mod menu for Remnant II on PC. It works with keyboard and mouse or a controller, and nothing changes in the game until you turn a row on.

The menu runs on [xtkit](https://github.com/XeTrinityz/xtkit), the kit my mods share.

## What it does

The menu has a page for each part of the game.

- Player: health, stamina, relic charges, cooldowns, refills, speed and noclip.
- Weapons: ammo, reloads, fire rate, melee speed, one-hit kills, recoil, spread and sway.
- Build: 23 bonuses to add to your stats, every archetype and trait, and trait points.
- Items: a list of the game's items with their own pictures, to give, upgrade or remove.
- World: what your campaign or adventure rolled and which of it you own, difficulty, enemies, game speed, the map, and markers for what's around you.
- Travel: teleport to anything the markers can find or to a spot you marked, or go to Ward 13 or the last World Stone.
- Players: everyone in your session, with help for your friends while you host.
- Tools: backups of your saves, and hiding the HUD.
- Settings: layout, menu size and side, opacity, the open key and the controller options.

Most rows are switches and sliders, and putting one back puts the game back. Rows that are on stay on through loads and game restarts. Others are one-off actions. Items, traits, archetype levels and trait points stay in your save, so make a backup in Tools first.

Rows that can't work right now, like most rows in the main menu, show a lock and the reason.

## Playing with friends

You need to be the host to change the game. When you join someone else, those rows are locked. Markers and the map still work.

I tested the Players page with a second player on my own PC, not with a friend online. If something is wrong there, send me the log.

## Requirements

- Remnant II on Steam, build 16320528. Other stores haven't been tested.
- [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) x64. It comes in the zip as `winmm.dll`.
- DirectX 12.

## Install

1. Open the game folder. In Steam, right-click Remnant II, then Manage, then Browse local files.
2. Copy the `Remnant2` folder from the zip into it and let it merge. You end up with `winmm.dll` next to `Remnant2-Win64-Shipping.exe` in `Remnant2\Binaries\Win64`, and `plugins\ThatRemnant2Mod.asi` beside it.
3. Start the game.

If another mod already gave you an ASI loader as `winmm.dll`, `version.dll` or `dinput8.dll`, keep yours and copy only the `plugins` folder.

When you update, copy the new files over the old ones. Your settings and backups stay.

## Controls

The menu has two layouts. Keyboard and mouse gets a window you click around in. A controller gets a sheet at the side of the screen. It follows whatever you used last, and Settings can pin one.

| Action | Keyboard | Controller |
|---|---|---|
| Open or close | F1 | Both sticks pressed in |
| Look around, or go back to the menu | Middle mouse | |
| Move | Arrow keys | D-pad |
| Change a value | Left, Right | D-pad left, right |
| Select or toggle | Enter | A |
| Back | Backspace | B |
| Previous or next tab | Page Up, Page Down | LB, RB |
| Reset a row | Delete | Y |
| A row's options | Space | X |

The game keeps running while the menu is open. You can change the open key in Settings, and turn off opening with the sticks there too.

### Hotkeys

With keyboard and mouse, point at a switch, slider, choice or button, press B and then the key you want, like F2 or Shift + F2. You can also click the small keycap after its name. Backspace takes it off again. The key works with the menu open or closed, and a message says what it did. On a slider it goes between the normal value and yours.

## Settings, backups and logs

Everything lives in `Win64\plugins\ThatRemnant2Mod`.

- `settings.toml` holds your settings and hotkeys. Delete it to go back to defaults.
- `saves` holds the backups you make in Tools. Restoring one puts every character back when you next start the game, and what you have then is backed up first.
- `logs\ThatRemnant2Mod.log` is this run. `logs\ThatRemnant2Mod.prev.log` is the run before.

When the game starts, the mod asks GitHub if there's a newer version and tells you if there is. It never downloads anything. Turn it off with Check for Updates in Settings, on the About tab.

## Other mods

The mod changes no game files. A pak mod or script that changes the same value as a row can clash with it, so leave that row alone or take the other mod out.

If a game update breaks something, the rows that need it stop working and the rest of the menu keeps going.

## Reporting a problem

Send `ThatRemnant2Mod.log` from the run where it went wrong. If the game crashed or you restarted it, send `ThatRemnant2Mod.prev.log` too.

## Known limits

- Items, traits and archetypes from a DLC you don't own stay locked.
- The game caps Damage Reduction at 80% with your armor counted in, and Skill Cooldown at -80%.
- A friend who died for good may not come back. The row says so when the game refuses.
- The spots you mark last until you close the game.
- Most of the testing was early in a campaign. Late game hasn't been tested.

## Uninstall

Delete `winmm.dll`, `plugins\ThatRemnant2Mod.asi` and the `plugins\ThatRemnant2Mod` folder from `Remnant2\Binaries\Win64`. Copy your backups out of the `saves` folder first if you want to keep them. Keep `winmm.dll` if another mod uses it.

## Building

You need Visual Studio 2022 or newer with the C++ desktop workload and its CMake tools. vcpkg comes with Visual Studio.

The mod builds on xtkit. Clone it into `external\xtkit`, or set `XTKIT_DIR` to a checkout you already have.

```
git clone https://github.com/XeTrinityz/xtkit.git external/xtkit
powershell -NoProfile -ExecutionPolicy Bypass -File dev/build.ps1 -Preset release
python external/xtkit/dev/pack.py
```

The zip is written to `dist`. `pack.py` needs `pefile` (`pip install pefile`).

## Credits

- [Ultimate ASI Loader](https://github.com/ThirteenAG/Ultimate-ASI-Loader) by ThirteenAG, MIT
- [Dear ImGui](https://github.com/ocornut/imgui), MIT
- [MinHook](https://github.com/TsudaKageyu/minhook), BSD 2-Clause
- [toml++](https://github.com/marzer/tomlplusplus), MIT
- [JSON for Modern C++](https://github.com/nlohmann/json), MIT
- [FreeType](https://freetype.org), FreeType License
- [zlib](https://zlib.net), zlib License
- [Manrope](https://github.com/sharanda/manrope) and [Space Grotesk](https://github.com/floriankarsten/space-grotesk), SIL Open Font License

Their licence texts ship in `plugins\ThatRemnant2Mod\licenses`.

## License

All rights reserved. Free to download and use for yourself. Re-uploading, selling, modifying or reusing any of it needs
my permission. See `LICENSE`.
