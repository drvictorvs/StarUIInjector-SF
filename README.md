# StarUI Injector SF

An SFSE plugin for Starfield that gives items their own icons in [StarUI Inventory](https://www.nexusmods.com/starfield/mods/773), from rule files, the way Inventory Interface Information Injector does for SkyUI in Skyrim.

StarUI Inventory picks each item's icon from a tag. It knows the tags of the game's own items by their FormIDs; items from other mods get the icon of their category (the aid cross, the pistol, the note). This plugin reads rule files that name items by plugin and FormID and the tag each should have, and sets those tags in StarUI's inventory, container and barter menus while they are open. It replaces none of StarUI's files, so StarUI can update without anything to rebuild.

Status: early (0.1.x), being tested in game. It also logs what StarUI shows for every item (see `bProbeLog`).

Requires [SFSE](https://www.nexusmods.com/starfield/mods/106), [Address Library for SFSE Plugins](https://www.nexusmods.com/starfield/mods/3256) and StarUI Inventory. Built for Starfield 1.16.244. No plugin (ESM/ESP) needed.

## Rule files

Every `.ini` file in `Data\SFSE\Plugins\StarUIInjector` is read when the game has loaded its data, in name order. A rule file has two sections:

```ini
[Tags]
; name = icon class, color (RRGGBB), sort
realfuel = Tags.GasCylinder, F0A848, 112

[Items]
; Plugin|FormID = tag
rbt_RealFuel_RE.esm|909 = realfuel  ; Ship Fuel
```

- **Items:** the plugin's file name, `|`, and the item's FormID within that plugin in hex (as xEdit shows it, without the load-order prefix). Light and medium plugins work the same way. The tag can be one from `[Tags]` in any rule file, or one of StarUI's own (for example `rgas`, `slate`, `key`, `junk`). Items of plugins that aren't loaded are skipped.
- **Tags:** an icon class from StarUI's icon library (`Data\Interface\StarUI Inventory Icons.swf`), with or without the `M8r.Starfield.Gfx.` in front, a color for the icon, and a number StarUI uses when sorting by tag. A tag with the name of one of StarUI's replaces it.
- Comments start with `;`.

StarUI's icon classes: `Cats.Aids`, `Cats.All`, `Cats.Ammo`, `Cats.Apparel`, `Cats.Helmets`, `Cats.Misc`, `Cats.NewItems`, `Cats.Notes`, `Cats.Packs`, `Cats.Resources`, `Cats.Spacesuits`, `Cats.Throwables`, `Cats.Weapons`, `Icon.Astronaut`, `Icon.Contraband`, `Icon.Safe`, `Icon.Ship`, `Icon.Stolen`, `Icon.Trader`, `Icon.TransferCargo`, `Rarity.Epic`, `Rarity.Legendary`, `Rarity.Rare`, `Tags.AtomsBond`, `Tags.Book`, `Tags.Cutter`, `Tags.GasCylinder`, `Tags.Ingot`, `Tags.Jewel`, `Tags.Keycard`, `Tags.Knife`, `Tags.Leaf`, `Tags.Magazine`, `Tags.MedFlask`, `Tags.MedPills2`, `Tags.Mine`, `Tags.Pistol`, `Tags.Plus`, `Tags.Rifle`, `Tags.Shotgun`, `Tags.Soup`, `Tags.Survey`, `Tags.Tablet`, `Tags.Trash`, `Tags.Treat`, `Tags.WrenchHammer`, `Tags.WrenchScrewdriver` (StarUI Inventory 2.5.2).

The plugin comes with rule files for Real Fuel - Immersive Exploration, Claimable POIs, Summoning of Ship - Ship Remote Control, The Gang's All Here and Gergel Ebanex.

To find an item's plugin and FormID, open the menu with `bProbeLog = 1`: the log lists every item its lists show.

## Settings

`Data\SFSE\Plugins\StarUIInjectorSF.ini`:

- `bEnabled`: 0 keeps the plugin from loading.
- `bProbeLog`: the first time each list of the inventory, container and barter menus shows items in a game session, log every item in it: its FormID, plugin and FormID within it, name, StarUI's tag and the rule's tag. `iProbeLimit` caps the items logged per list.
- `bDebugLog` (on by default while the plugin is being tested): log every item the plugin retags, whether StarUI kept the new tag, and how many rows were redrawn.

The log is `StarUIInjectorSF.log` in `Documents\My Games\Starfield\SFSE\Logs`.

## How it works

StarUI tags each entry of a list once, when the list gets its entries (`entry._starUIParsed`, with the tag and the tag's definition), and each row draws its icon from that tag. When one of the three menus is open, the plugin finds StarUI's tag table (`M8r.Starfield.Model.FormTags.tagsToClass`) and adds the rule files' tags to it. It finds the menu's lists (the game's `BSScrollingContainer` with StarUI's hook object), reads the entries shown through the list's public `entryCount` and `GetDataForEntry` (its entry arrays are protected, out of a native plugin's reach), sets the tag of every entry a rule names, and redraws the rows on screen the way StarUI's list does (the row's `SetEntryText`, StarUI's `eventEntryAfterSetEntryText`, and for column rows `colsExtension.updateColumns`, which draws the tag icon). It looks again when a list shows other entries, and every half second. It does this right after the game advances its menus, on the thread that advances them. In a menu without StarUI's tag table, it does nothing.

## Build

Needs Visual Studio 2026 (C++ desktop workload) and [xmake](https://xmake.io) 3.0 or later. Put [OSF's fork of CommonLibSF](https://github.com/ozooma10/commonlibsf) (commit `42425651185684675b7d31d503f1b38eeb6753d3`) next to this folder, as `../commonlibsf`, then:

```
xmake config --mode=releasedbg
xmake build
```

The build copies `StarUIInjectorSF.dll` and its `.pdb` to `dist/Data/SFSE/Plugins`, so `dist/Data` is the whole mod. Every push to `main` is built by GitHub Actions; a new version in `xmake.lua` is published as a release.

## License

GPL-3.0 (`LICENSE`).
