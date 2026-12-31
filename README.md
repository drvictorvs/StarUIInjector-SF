# StarUI Injector SF

An SFSE plugin for Starfield that gives items their own icons in [StarUI Inventory](https://www.nexusmods.com/starfield/mods/773), from rule files, the way Inventory Interface Information Injector does for SkyUI in Skyrim.

StarUI Inventory picks each item's icon from a tag. It knows the tags of the game's own items by their FormIDs; items from other mods get the icon of their category (the aid cross, the pistol, the note). This plugin reads rule files that give items tags, by plugin and FormID or by EditorID pattern, and sets those tags in StarUI's inventory, container and barter menus while they are open. Tags can use StarUI's icons or icons from icon libraries the plugin loads into StarUI's menus (it comes with one). It replaces none of StarUI's files, so StarUI can update without anything to rebuild.

Status: early (0.x), being tested in game. It also logs what StarUI shows for every item (see `bProbeLog`).

Requires [SFSE](https://www.nexusmods.com/starfield/mods/106), [Address Library for SFSE Plugins](https://www.nexusmods.com/starfield/mods/3256) and StarUI Inventory. Built for Starfield 1.16.244. No plugin (ESM/ESP) needed.

## Rule files

Every `.ini` file in `Data\SFSE\Plugins\StarUIInjector` is read when the game has loaded its data, in name order. A rule file has up to four sections. The inventory sections are shown below.

```ini
[Tags]
; name = icon class [| fallback class ...], color (RRGGBB), sort
realfuel = Tags.GasCylinder, F0A848, 112
pants = StarUIInjector.Pants | Cats.Apparel, C8B48C, 401

[Items]
; Plugin|FormID = tag
rbt_RealFuel_RE.esm|909 = realfuel  ; Ship Fuel

[EditorIDs]
; EditorID pattern = tag
*MOS_*_bottom* = pants
```

- **Items:** the plugin's file name, `|`, and the item's FormID within that plugin in hex (as xEdit shows it, without the load-order prefix). Light and medium plugins work the same way. The tag can be one from `[Tags]` in any rule file, or one of StarUI's own (for example `rgas`, `slate`, `key`, `junk`). Items of plugins that aren't loaded are skipped.
- **EditorIDs:** a pattern for the EditorID of the item's base form (the item, such as the ARMO record, not its parts): `*` stands for any run of characters, `?` for any one; case doesn't matter; the pattern must match the whole EditorID, so `*Glasses_*` matches EditorIDs that contain `Glasses_` anywhere. An item with an `[Items]` rule keeps it; otherwise the first pattern that matches, in file and line order, gives the tag. The probe log shows each item's EditorID.
- **Tags:** an icon class, a color for the icon, and a number StarUI uses when sorting by tag. StarUI's icons are written `Tags.X`, `Cats.X`, `Icon.X` or `Rarity.X` (the list is below); classes from an icon library are written in full, such as `StarUIInjector.Pants`. Several classes separated by `|` are tried in turn, and the first one the menu has is used, so a tag can fall back to one of StarUI's icons when an icon library is missing. A tag with the name of one of StarUI's replaces it.
- Comments start with `;`.

StarUI's icon classes: `Cats.Aids`, `Cats.All`, `Cats.Ammo`, `Cats.Apparel`, `Cats.Helmets`, `Cats.Misc`, `Cats.NewItems`, `Cats.Notes`, `Cats.Packs`, `Cats.Resources`, `Cats.Spacesuits`, `Cats.Throwables`, `Cats.Weapons`, `Icon.Astronaut`, `Icon.Contraband`, `Icon.Safe`, `Icon.Ship`, `Icon.Stolen`, `Icon.Trader`, `Icon.TransferCargo`, `Rarity.Epic`, `Rarity.Legendary`, `Rarity.Rare`, `Tags.AtomsBond`, `Tags.Book`, `Tags.Cutter`, `Tags.GasCylinder`, `Tags.Ingot`, `Tags.Jewel`, `Tags.Keycard`, `Tags.Knife`, `Tags.Leaf`, `Tags.Magazine`, `Tags.MedFlask`, `Tags.MedPills2`, `Tags.Mine`, `Tags.Pistol`, `Tags.Plus`, `Tags.Rifle`, `Tags.Shotgun`, `Tags.Soup`, `Tags.Survey`, `Tags.Tablet`, `Tags.Trash`, `Tags.Treat`, `Tags.WrenchHammer`, `Tags.WrenchScrewdriver` (StarUI Inventory 2.5.2).

The plugin's icon library (`Data\Interface\StarUIInjector\StarUIInjectorSF Icons.swf`) has these classes: `StarUIInjector.Pants`, `StarUIInjector.Shirt`, `StarUIInjector.Hat`, `StarUIInjector.Watch`, `StarUIInjector.Glasses`, `StarUIInjector.Boots`, `StarUIInjector.FuelCan`, `StarUIInjector.FuelCanEmpty`, `StarUIInjector.FuelCase`, `StarUIInjector.Flame`, `StarUIInjector.Snowflake`, `StarUIInjector.Hazard`, `StarUIInjector.ClaimBeacon`, `StarUIInjector.ShipRemote`, `StarUIInjector.Crew`, `StarUIInjector.RayGun`, `StarUIInjector.Sliders`.

The plugin comes with rule files for Real Fuel - Immersive Exploration, Claimable POIs, Summoning of Ship - Ship Remote Control, The Gang's All Here and Gergel Ebanex (with StarUI's icons), and `Apparel.ini`, which tags by EditorID Modular Outfit System's bottoms (`*MOS_*_bottom*`), tops (`*MOS_*_top*`) and boots (`*MOS_*_boots*`), hats (`*Clothes*_Hat*`), Chronomark watches (`*Chronomark*`) and glasses (`*Glasses_*`).

## HUD activation icons

The optional HUD feature adds a pictogram to the left of the name in a rollover prompt. It uses the same menu tick as the inventory integration. It reads the crosshair reference's base object and locates the activation widget in HUDMenu. It follows StarUI HUD's crosshair label, world label or loot list title, or the visible vanilla header. It does not replace a game SWF or change the action, key binding, or label. The HUD feature does not require the StarUI inventory tag table.

Use the separate [HUD] section in any rule file. The bundled defaults are in [Hud.ini](dist/Data/SFSE/Plugins/StarUIInjector/Hud.ini). The Lodge mission board is reference 00137573 with base object 00137579.

    [HUD]
    Starfield.esm|137579 = Constellation
    ACTI:*MissionBoard* = Missions
    FURN:*WorkbenchChem* = Chem
    FURN:*SleepingBag* = Bed

An exact plugin and local base FormID wins. Later exact rules replace earlier ones. Otherwise the first matching record type and EditorID glob wins. Put custom patterns in a file such as 00-MyHud.ini so they run before the bundled catchalls. Supported types are ACTI, FURN, CONT, DOOR and TERM. A single wildcard matches even an empty EditorID. Remove a type's catchall to leave unmatched prompts alone.

The value is the filename without extension of a standalone 64 by 64 SWF in Data\Interface\StarUIInjector\HUD. Use letters, digits, underscores and hyphens. Run **python tools/icons/build_hud.py** with Shapely installed to regenerate the bundled movies. The HUD loads them on demand and reuses them in the current text clip.

For a smoke test, aim at the Lodge mission board, then a chair, a bed, and a crafting station. Look away and open and close inventory. Check that the icon changes with the label and disappears when the prompt closes. Test both text sizes. With debug logging on, look for HUD target IDs, header discovery and movie loads. A placement log line identifies the label, coordinates, dimensions and loader visibility. A replacement HUD with a different header layout can prevent discovery. Disable this feature independently with bHUDIcons.

## Icon libraries

Every `.swf` file in `Data\Interface\StarUIInjector` is an icon library: when a menu opens, the plugin loads it into the application domain of StarUI's own icon library, where StarUI looks icon classes up by name. An icon is a class there that StarUI can build like its own: a sprite extending `M8r.Starfield.Gfx.IconBaseAdapt` (for StarUI's 64-unit grid) holding a white shape, which StarUI colors. `tools/icons` builds the plugin's library from shapely silhouettes (`python build_icons.py "<path>/StarUIInjectorSF Icons.swf"`); other mods can ship their own library with classes in a package of their own.

To find an item's plugin and FormID, open the menu with `bProbeLog = 1`: the log lists every item its lists show.

## Settings

- **bHUDIcons** enables rollover icons by default. Set it to 0 to keep only the inventory integration.

`Data\SFSE\Plugins\StarUIInjectorSF.ini`:

- `bEnabled`: 0 keeps the plugin from loading.
- `bProbeLog`: the first time each list of the inventory, container and barter menus shows items in a game session, log every item in it: its FormID, plugin and FormID within it, EditorID, name, StarUI's tag and the rule's tag. `iProbeLimit` caps the items logged per list.
- `bDebugLog` (on by default while the plugin is being tested): log every item the plugin retags and every EditorID pattern match, whether StarUI kept the new tag, and how lists were refreshed.

The log is `StarUIInjectorSF.log` in `Documents\My Games\Starfield\SFSE\Logs`.

## How it works

StarUI tags each entry of a list once, when the list gets its entries (`entry._starUIParsed`, with the tag and the tag's definition), and each row draws its icon from that tag. When one of the three menus is open, the plugin finds StarUI's tag table (`M8r.Starfield.Model.FormTags.tagsToClass`), loads its icon libraries (see above), and adds the rule files' tags to the table, each with the first of its classes the menu has.

It then finds the menu's lists (the game's `BSScrollingContainer` with StarUI's hook object, `mod`) and follows the menu's item data: a menu gets its items through `Shared.AS3.Data.BSUIDataManager.Subscribe(name, handler)` (`PlayerInventoryData` in the inventory, `ContainerInventoryData` and the like in the container and barter menus), and on each update its handler hands the list the new entries, StarUI tags them and the list draws. The plugin subscribes a native function to the same data after the menu has; its function runs right after the menu's, in the same dispatch, before the frame is shown. It sets the rule tags on every item in the menu's data (`PlayerInventoryData.aItems` and the like) and has the list update itself through its public `UpdateContainerRect`, which rebuilds StarUI's subcategory sidebar and redraws the rows, so StarUI's own icons for those items never reach the screen.

As a fallback (if the data can't be followed), for the menu's first fill (before the plugin is set up) and as a safety net, it also checks the entries a list shows (`entryCount`, `GetDataForEntry`; the list's entry arrays are protected, out of a native plugin's reach) when they change and every half second, and if it changes a tag, it has the list update itself through its public `UpdateContainerRect`. This all happens on the thread that advances the menus. The inventory integration skips menus without StarUI's tag table.

## Build

Needs Visual Studio 2026 (C++ desktop workload) and [xmake](https://xmake.io) 3.0 or later. Put [OSF's fork of CommonLibSF](https://github.com/ozooma10/commonlibsf) (commit `42425651185684675b7d31d503f1b38eeb6753d3`) next to this folder, as `../commonlibsf`, then:

```
xmake config --mode=releasedbg
xmake build
```

The build copies `StarUIInjectorSF.dll` and its `.pdb` to `dist/Data/SFSE/Plugins`, so `dist/Data` is the whole mod. Every push to `main` is built by GitHub Actions; a new version in `xmake.lua` is published as a release.

## License

GPL-3.0 (`LICENSE`).
