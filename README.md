# StarUI Injector SF

An SFSE plugin for Starfield that gives items their own icons in [StarUI Inventory](https://www.nexusmods.com/starfield/mods/773), from rule files, the way Inventory Interface Information Injector does for SkyUI in Skyrim.

StarUI Inventory picks each item's icon from a tag. It knows the tags of the game's own items by their FormIDs; items from other mods get the icon of their category (the aid cross, the pistol, the note). This plugin reads rule files that give items tags, by plugin and FormID, by EditorID pattern or by name pattern, and sets those tags in StarUI's inventory, container and barter menus while they are open, and in [StarUI HUD](https://www.nexusmods.com/starfield/mods/3444)'s loot list and its label and item card for the item under the crosshair. Rules can also color items' icons, such as apparel in its faction's color, and a key in the menu (F3) picks a color for the item under the cursor. Tags can use StarUI's icons or icons from icon libraries the plugin loads into StarUI's menus (it comes with one). It replaces none of StarUI's files, so StarUI can update without anything to rebuild.

Status: early (0.x), being tested in game. It also logs what StarUI shows for every item (see `bProbeLog`).

Requires [SFSE](https://www.nexusmods.com/starfield/mods/106), [Address Library for SFSE Plugins](https://www.nexusmods.com/starfield/mods/3256) and StarUI Inventory. Works with StarUI HUD's loot list and item under the crosshair when StarUI HUD is installed, and with [OSF Settings](https://github.com/ozooma10/osf-settings-slim) for its settings in game. Built for Starfield 1.16.244. No plugin (ESM/ESP) needed.

## Rule files

Every `.ini` file in `Data\SFSE\Plugins\StarUIInjector` is read when the game has loaded its data, in name order. A rule file has up to eleven sections (`[HUD]` has its own part below):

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

[Names]
; name pattern = tag
Backpack (*) = backpack

[Colors]
; EditorID pattern = RRGGBB[, record types]
*Crimson* = DC2840, ARMO

[NameColors]
; name pattern = RRGGBB[, record types]
UC * = 4C8DF0, ARMO

[ItemColors]
; Plugin|FormID = RRGGBB
Starfield.esm|2B559C = DC2840

[ItemIcons]
; Plugin|FormID = icon class [| fallback ...][, RRGGBB]
Starfield.esm|3A21 = SettledSystemsFood.Item00003A21 | Tags.Soup, CDD45A  ; Pear

[Variants]
; tag + condition & condition ... = icon class [| fallback ...], RRGGBB (or damage)
pistol + damage:energy = StarUIInjector.PistolEnergy | Tags.Pistol, damage

[DamageColors]
; damage family = RRGGBB (blank: the tag's own color)
energy = F2C438

[NameIcons]
; condition & condition ... = character(s), RRGGBB
quest = U+F806, 3C8CF0
effect:FortifyCarryWeight* = U+F489, E8B040
```

- **Items:** the plugin's file name, `|`, and the item's FormID within that plugin in hex (as xEdit shows it, without the load-order prefix). Light and medium plugins work the same way. The tag can be one from `[Tags]` in any rule file, or one of StarUI's own (for example `rgas`, `slate`, `key`, `junk`). Items of plugins that aren't loaded are skipped.
- **EditorIDs:** a pattern for the EditorID of the item's base form (the item, such as the ARMO record, not its parts): `*` stands for any run of characters, `?` for any one; case doesn't matter; the pattern must match the whole EditorID, so `*Glasses_*` matches EditorIDs that contain `Glasses_` anywhere. An item with an `[Items]` rule keeps it; otherwise the first `[EditorIDs]` or `[Names]` pattern that matches, in file and line order, gives the tag, so narrower patterns go first. After the tag, a pattern can name record types (`ARMO`, `WEAP`, `ALCH`, `MISC`, `BOOK`, `AMMO`, `KEYM` and so on, separated by spaces), and then only items of those types match it: `* Belt = belt, ARMO`. The probe log shows each item's EditorID.
- **Names:** a pattern, written the same way, for the name of the item's base form, in the game's language (without the prefixes of modded items, such as "Calibrated").
- **Colors** and **NameColors:** the color of the item's icon, by EditorID or name pattern, optionally only for some record types. The color goes with whatever tag the item ends up with, a rule's or StarUI's own, so `*Crimson* = DC2840, ARMO` turns a Crimson Fleet spacesuit's spacesuit icon crimson, and a Modular Outfit System top's shirt icon. The first `[Colors]` or `[NameColors]` pattern that matches, in file and line order, gives the color. StarUI keeps one color per tag, so the plugin gives such an item a copy of its tag in the new color (`shirt~DC2840`), for its icon only: the item keeps its tag, so it stays in its tag's group in StarUI's sidebar (see "Sidebar groups" and "How it works"). Colors need the parser patch (`bPatchStarUIParser`).
- **ItemColors:** one item's color, by plugin and FormID as in `[Items]`; it comes before every `[Colors]` and `[NameColors]` pattern. The color picker (below) writes the colors you pick to `UserColors.ini` in this section, and those come before any other file's.
- **ItemIcons:** one item's icon, and its color, by plugin and FormID as in `[Items]`. The item keeps its tag (a rule's or StarUI's), and so its group in StarUI's sidebar: only its icon changes, in the rows of StarUI's lists. It comes before every `[Variants]` line; `next` for the color takes the color of the first `[Variants]` line the item meets. A `[Colors]`, `[NameColors]` or `[ItemColors]` color comes first, as for variants. Needs the parser patch.
- **Variants:** an icon and/or color of their own for the items with a tag (StarUI's or a rule's; `*` and `?` work here too, and `|` separates several tags, as in `chem|aid + ...`) that meet every condition after the `+`. The first line an item meets wins. Like colors, a variant is a copy of the item's tag (`pistol~v2`) for the item's icon only, so the item stays in its tag's group in StarUI's sidebar; lines with the same icon classes and color make the same copy. For the color, `damage` stands for the color `[DamageColors]` gives the item's damage family (see `damage:` below), so one line colors energy, EM and physical items each their own way; a `[Colors]` or `[NameColors]` color comes first. `next` for the color splits the look in two: the item takes that line's icon, and the color of the next line below that it meets (only its color; with none, its tag's own), so a line can give some items the icon of their model while the lines below still color them by what they do. Needs the parser patch.
- **DamageColors:** the colors `damage` stands for, by family: `physical`, `energy`, `electric`, `particle`, `em`. A blank color keeps the tag's own; `electric` falls back to `energy`'s.
- **NameIcons:** small icons after the item's name in StarUI's lists, for the items that meet every condition: one or more characters, written `U+XXXX` (or as themselves), and a color. Every line an item meets adds its icon, in order, up to `iMaxNameIcons`, with `iNameIconSpacing` pixels after each (also between two pictures in one icon, but not before the small arrows and plus, `U+F2C3` to `U+F2C5`); an icon whose first character is already there is skipped, so two effects of one kind show one icon. The plugin's own rule files use the icons of [IconSortingTags](https://www.nexusmods.com/starfield/mods/312)' fonts (`U+F0E0` to `U+F89C`), so those fonts (its `Interface\fonts_*.gfx`) must be installed; other fonts show other characters, or none. The icons go in `entry._starUI_sName`, which StarUI's rows show (as HTML) instead of the name when it is set; the item card keeps the plain name. Needs the parser patch.
- **Conditions** (for Variants and NameIcons), joined with `&`, each one negated with `!` in front:
  - `quest`: a quest item the player carries (the game's own check, for each stack in the player's inventory);
  - `damage:physical`, `damage:energy`, `damage:electric`, `damage:particle` (physical with energy or electric) or `damage:em` (any electromagnetic): an item's damage, from the menu's data for that item (with its mods: weapons, grenades and mines). A damage type counts when it is at least a tenth of the item's largest (mines carry a token 1 physical beside their real damage). `damage:energy` also takes electric-only items;
  - `effect:` an aid item's magic effect, by EditorID pattern (any of its effects);
  - `keyword:` a keyword of the item's base form, by EditorID pattern;
  - `editorid:`, `name:`, `tag:` patterns, and `type:` record types (`type:ALCH`).

  In any of them, `|` separates alternatives, any one of which will do: `effect:FortifyO2*|DamageO2*`, `editorid:*liquor*|*whiskey*`, `damage:energy|particle`.
- **Tags:** an icon class, a color for the icon, and a number StarUI uses when sorting by tag. StarUI's icons are written `Tags.X`, `Cats.X`, `Icon.X` or `Rarity.X` (the list is below); classes from an icon library are written in full, such as `StarUIInjector.Pants`. Several classes separated by `|` are tried in turn, and the first one the menu has is used, so a tag can fall back to one of StarUI's icons when an icon library is missing. A tag with the name of one of StarUI's replaces it.
- Comments start with `;`.

StarUI's icon classes: `Cats.Aids`, `Cats.All`, `Cats.Ammo`, `Cats.Apparel`, `Cats.Helmets`, `Cats.Misc`, `Cats.NewItems`, `Cats.Notes`, `Cats.Packs`, `Cats.Resources`, `Cats.Spacesuits`, `Cats.Throwables`, `Cats.Weapons`, `Icon.Astronaut`, `Icon.Contraband`, `Icon.Safe`, `Icon.Ship`, `Icon.Stolen`, `Icon.Trader`, `Icon.TransferCargo`, `Rarity.Epic`, `Rarity.Legendary`, `Rarity.Rare`, `Tags.AtomsBond`, `Tags.Book`, `Tags.Cutter`, `Tags.GasCylinder`, `Tags.Ingot`, `Tags.Jewel`, `Tags.Keycard`, `Tags.Knife`, `Tags.Leaf`, `Tags.Magazine`, `Tags.MedFlask`, `Tags.MedPills2`, `Tags.Mine`, `Tags.Pistol`, `Tags.Plus`, `Tags.Rifle`, `Tags.Shotgun`, `Tags.Soup`, `Tags.Survey`, `Tags.Tablet`, `Tags.Trash`, `Tags.Treat`, `Tags.WrenchHammer`, `Tags.WrenchScrewdriver` (StarUI Inventory 2.5.2).

The plugin's icon library (`Data\Interface\StarUIInjector\StarUIInjectorSF Icons.swf`) has these classes: `StarUIInjector.Pants`, `StarUIInjector.Shirt`, `StarUIInjector.Hat`, `StarUIInjector.Watch`, `StarUIInjector.Glasses`, `StarUIInjector.Boots`, `StarUIInjector.FuelCan`, `StarUIInjector.FuelCanEmpty`, `StarUIInjector.FuelCase`, `StarUIInjector.Flame`, `StarUIInjector.Snowflake`, `StarUIInjector.Hazard`, `StarUIInjector.ClaimBeacon`, `StarUIInjector.ShipRemote`, `StarUIInjector.Crew`, `StarUIInjector.RayGun`, `StarUIInjector.Sliders`, `StarUIInjector.AIChat`, `StarUIInjector.ChatLog`, `StarUIInjector.Parcel`, `StarUIInjector.Jetpack`, `StarUIInjector.Jacket`, `StarUIInjector.Necklace`, `StarUIInjector.Mask`, `StarUIInjector.Headphones`, `StarUIInjector.Belt`, `StarUIInjector.Gloves`, `StarUIInjector.Backpack`, `StarUIInjector.CyberArm`, `StarUIInjector.Blocked`; for weapons, `StarUIInjector.X` with X one of `Pistol`, `Rifle`, `Shotgun` and `Heavy` followed by one of `Physical`, `Energy`, `Particle` and `EM` (the weapon with a cartridge, a bolt, an atom or a magnet); for chems and treatments, `StarUIInjector.DrugHealth`, `HealthPlus`, `DrugCarry`, `DrugRanged`, `DrugMelee`, `DrugResist`, `DrugEnergyResist`, `DrugAccuracy`, `DrugOxygen`, `DrugSpeed`, `DrugStealth`, `DrugSlowTime`, `DrugSpeech`, `DrugMind`, `DrugAddiction`, `DrugBandage` and `DrugAntibiotic`; `StarUIInjector.Astra`; and for ammo, `StarUIInjector.AmmoPistol`, `AmmoRifle`, `AmmoCaseless`, `AmmoCT`, `AmmoMag`, `AmmoShell`, `AmmoRivet`, `AmmoGrenade`, `AmmoCell`, `AmmoFuseLight`, `AmmoFuseHeavy` and `AmmoRocket`; for grenades and mines, `StarUIInjector.GrenadeFrag`, `GrenadeImpact`, `GrenadeShrapnel`, `GrenadeVortex`, `MineFrag`, `MineCryo`, `MineInferno`, `MineStun`, `MineToxic` and `TeslaPylon`.

[IconSortingTags](https://www.nexusmods.com/starfield/mods/312)' icons are classes too, `StarUIInjector.IST_XXXX` for its character `U+XXXX` (`IST_F0E0` to `IST_F89C`), but they are not shipped with the plugin. IconSortingTags draws its icons as characters of the game's fonts, which it replaces; when the game's data has loaded, the plugin reads the outlines of the characters the rule files name from those fonts (a loose `Data/Interface/fonts_en.gfx`, its `NB Architekt Light`) and writes them as an icon library, `Data/Interface/StarUIInjector/IconSortingTags Icons.swf` (under Mod Organizer, in Overwrite): each icon a white shape of the outline, centered in StarUI's 64-unit grid like the plugin's own icons. The file is rewritten only when it changes, so a new `IST_` class in a rule file, or a new version of IconSortingTags, shows from the next start. Without IconSortingTags there is no such library, and the next class each rule names stands in, as with `bIconSortingTags = 0` (the rule files that come with the plugin name the plugin's own drawing after each `IST_` class where there is one).

The plugin comes with rule files for:

- Real Fuel - Immersive Exploration (with its Suppression Field), Claimable POIs, Summoning of Ship - Ship Remote Control, The Gang's All Here and Gergel Ebanex (with StarUI's icons);
- AISS - AI Settled Systems: the AI Conversation Link, the Companion Log, the setup and tester items, and the items its jobs have you carry (`X2357AISS_JobItem_*`, a parcel);
- Mojo - Immersive Jetpacks (its flight mode items and High Octane Fuel), Useful Brigs (its menu item) and Extremophile (its debug items);
- `Apparel.ini`, an icon for each kind of garment, by name (`* Jacket`, `* Belt *`, `Backpack (*)`...) and by EditorID (Modular Outfit System's `*MOS_*_top*`, `*MOS_*__jacket*`, `*MOS_*_bottom*`, `*MOS_*_boots*`; `*Clothes*_Hat*`, `*Chronomark*`, `*Glasses_*`): hats, glasses, masks, headphones, necklaces, shirts, jackets (and vests, coats, ponchos, capes), gloves, cyberarms, watches, belts, pants, boots and backpacks, for Modular Outfit System, Eit Clothiers Plus, Crimson X, Starfield Backpacks, KZ Aggregation of Scraps and the game's own clothes;
- `ColouredFlannels.ini`: Coloured Flannels and Berets, each in its own color;
- `Weapons.ini`: StarUI's pistols, rifles, shotguns and heavy weapons with a badge for their damage (physical, energy, particle or EM), in the colors of its `[DamageColors]`: physical keeps StarUI's color, energy yellow, particle violet, EM cyan, electric periwinkle; melee weapons with a drawing of their model (Combat Knife, Rescue Axe, Tanto, Barrow Knife, Ripshank, Wakizashi, UC Naval Cutlass, Osmium Dagger, Va'ruun Painblade, Va'ruun Schimaz, and the unique ones made from them), by EditorID, in their damage's color;
- `Throwables.ini`: an icon for each kind of grenade and mine, drawn after its model where there is one to go by (frag, impact, shrapnel and vortex grenades; fragmentation, cryo, inferno, stun and toxic gas mines; Tesla pylons), colored by what it does (cryo light blue, fire orange, toxic green) and otherwise by its damage;
- `Aid.ini`: every aid item with an icon drawn after its model in the game, colored by what it does: the chems' inhaler (Amp, Boudicca, Frostwolf, Panopticon, Paramour, Red Trench, Snake Oil, Penicillin X, Pick-Me-Up, O2 Shot, Junk Flush), the injector pens (Heart+ and Addichrone; Infantry Alpha and Synapse Alpha), NeuroDyne's injector gun for med packs, trauma packs and emergency kits (each in its own color, as in the game), the treatments' foil pouches with what they hold on the label (a bandage roll, a syringe, an inhaler, a spray, an injector; by what the treatment treats, so other mods' treatments get one too), the pill bottles (Hippolyta, CQB-X), Aurora's vial, Whiteout's and Squall's vaporizer, the stims (Battlestim, Reconstim) and Alien Genetic Material's specimen jar; Neurajack has the inhaler. Chems are known by their names in English; other chems get an icon for their main effect (IconSortingTags', else the plugin's own). An icon after the name for each of an item's effects (health, carry weight, resistances, damage, accuracy, speed, stealth, slow time, persuasion and barter, companion affinity, research, XP, oxygen, boost pack, addiction, the five treatments);
- `Ammo.ini`: ammo by the shape it most likely has (pistol and rifle cartridges, caseless blocks, cased telescoped rounds, magnetic darts for the MI Arrays, shotgun shells, rivets, 40mm grenades, laser power cells, light and heavy particle fuses, rockets), by FormID for the game's ammo and by name for other plugins' ammo, colored like the weapons that fire it (physical in StarUI's ammo color, laser yellow, particle violet);
- `Resources.ini` gives 407 crafting resources their own icons and colors by FormID. Harvested parts share the icon of the material they supply. Metals have individual colors on an ingot silhouette, and minerals use crystals. The English names Resin and Resin (source) also work for modded MISC resources. The original tags still control sidebar grouping. Edit `tools/icons/resources.csv` for the palette and assignments, then run `python tools/icons/build_resources.py` with Shapely 2 to regenerate the rules and `StarUIResources.swf`.
- `SettledSystemsFood.ini`: the game's 277 foods and drinks (Starfield.esm's items with `InventoryCategoryAidFood`: produce, meals, snacks, packaged food, coffee, tea, beer, wine, liquor, sodas…), each with a pictogram of its own from the icon library `SettledSystemsFood.swf`, in a color of its own after what the food or drink looks like (a red tomato, a green lime, amber whiskey, a brown coffee, a pale lager, a red or white wine), by FormID (so for the game in any language). They keep StarUI's food tag, so they stay together in its Food group in the sidebar;
- `Misc.ini`: an icon for each kind of miscellaneous item StarUI files as misc (not junk): action figures, schematics, Astra, and IconSortingTags' icons by its own rules for these items (digipicks, Aurora, samples, liquor, maps, cards, artifacts, mission cargo, contraband, tools, kitchenware, toys and the rest);

  The 80 additional EditorIDs in this file match only when StarUI assigns the `misc` tag. The bundled `StarUIMisc.swf` adds 42 silhouettes for primers and diodes, neuroamps, stat upgrades, quest objects, Vortex materials, power cores, pets and other items. These drawings work without IconSortingTags. Run `python tools/icons/build_misc.py` with Shapely installed to rebuild the library and check its class names against `Misc.ini`.

- `QuestItems.ini`: a blue icon after the name of the quest items you carry;
- `Factions.ini`, which colors apparel by faction, by name and then by EditorID: the United Colonies blue, the Crimson Fleet (and pirates and corsairs) crimson, the Freestar Collective gold, and Ryujin, House Va'ruun, Ecliptic, the Trackers Alliance, the Starborn, Paradiso and mercenaries colors of their own.

## Picking colors in game

In the inventory, container or barter menu, put the cursor over an item and press F3: a 4 by 4 grid opens next to it with the item's icon in its usual color first (marked with a circular arrow), then in fifteen colors. Click a color to give the item that color, or the first one to give it back its usual color (the rule files', else StarUI's). Clicking anywhere else, or F3 again, closes the grid. The item's icon changes at once, in every list of the menu, and keeps the color from then on.

The colors come from the color schemes of the rule files that come with the plugin, row by row: crimson (`DC2840`), fire orange (`F08A3C`) and energy yellow (`F2C438`) after the usual color; toxic green (`8CD860`), teal (`3EC6C0`), blue (`4C8DF0`) and violet (`B07CF0`); pink (`F08890`), brown (`A0704A`), the apparel tags' beige (`C8B48C`) and olive (`9AA650`); then white (`FFFFFF`), light gray (`B4B8BC`), dark gray (`6E7378`) and a near black (`3C3E44`: a true black icon would vanish on StarUI's dark rows). `sColorPalette` sets your own.

## Sidebar groups

StarUI's sidebar groups the items of a category by their tags. An item with an icon or color of its own (a `[Variants]` or `[ItemIcons]` line, a `[Colors]` pattern, a color picked in game) stays in its tag's group, and only its row shows its own icon: all food stays under Food, each pistol under Pistols whatever its damage, each shirt under Shirts whatever its color. Category by category (Weapons, Spacesuits, Packs, Helmets, Apparel, Throwables, Ammo, Aid, Notes, Resources, Misc), `bKeepGroups<Category> = 0`, or the switch of that name on the plugin's OSF Settings page, makes each such icon or color a sidebar group of its own instead (energy pistols apart from physical ones, crimson shirts apart from blue ones). The change shows the next time a menu opens. Keeping the groups needs StarUI's rows patched (see "How it works"); in a movie whose rows the patch can't find, every icon or color of its own is a group of its own.

Each color picked is saved in `Data\SFSE\Plugins\StarUIInjector\UserColors.ini`, as an `[ItemColors]` line with the item's plugin, FormID and name; the plugin rewrites the file each time. The plugin doesn't ship it: the first color picked creates it (under Mod Organizer, in Overwrite, from where it can be moved to a mod of its own so that updating the plugin never touches it). Items of plugins that aren't loaded keep their lines. An item made during the game (a FormID starting with `FF`) keeps its color until the game is closed, but can't be saved.

The picker works with the mouse; it needs the parser patch (`bPatchStarUIParser`) like the other colors.

## HUD activation icons

The optional HUD feature adds a pictogram to the left of the name in a rollover prompt. It uses the same menu tick as the inventory integration. It reads the crosshair reference's base object and locates the activation widget in HUDMenu. It follows StarUI HUD's crosshair label, world label or loot list title, or the visible vanilla header. It does not replace a game SWF or change the action, key binding, or label. The HUD feature does not require the StarUI inventory tag table.

The icon takes its look from the name beside it, so it follows the game, StarUI HUD's settings and any theme without a patch: the color of the letters (also when it changes, as for stealing or contraband), their opacity, and their drop shadow or glow. Draw the movies in white. In the loot list's header the color is on the loader itself, named SUII_ and the icon's name, and is only set when the name's color changes, so a theme can still put its own there.

Use the separate [HUD] section in any rule file. The bundled defaults are in [Hud.ini](dist/Data/SFSE/Plugins/StarUIInjector/Hud.ini). The Lodge mission board is reference 00137573 with base object 00137579.

    [HUD]
    Starfield.esm|137579 = Constellation
    ACTI:*MissionBoard* = Missions
    FURN:*WorkbenchChem* = Chem
    FURN:*SleepingBag* = Bed

An exact plugin and local base FormID wins. Later exact rules replace earlier ones. Otherwise the first matching record type and EditorID glob wins. Put custom patterns in a file such as 00-MyHud.ini so they run before the bundled catchalls. Supported types are ACTI, FURN, CONT, DOOR and TERM. A single wildcard matches even an empty EditorID. Remove a type's catchall to leave unmatched prompts alone.

The value is the filename without extension of a standalone 64 by 64 SWF in Data\Interface\StarUIInjector\HUD. Use letters, digits, underscores and hyphens. Run **python tools/icons/build_hud.py** with Shapely installed to regenerate the bundled movies. The HUD loads them on demand and reuses them in the current text clip.

For a smoke test, aim at the Lodge mission board, then a chair, a bed, and a crafting station. Look away and open and close inventory. Check that the icon changes with the label and disappears when the prompt closes. Test both text sizes. With debug logging on, look for HUD target IDs, header discovery and movie loads. A placement log line identifies the label, coordinates, dimensions and loader visibility. A replacement HUD with a different header layout can prevent discovery. Disable this feature independently with bHUDIcons.

## Favorites menu icons

The game's favorites menu (the quick-select wheel) shows the rule files' icons too: an item's `[ItemIcons]` or `[Variants]` icon, else its tag's. It works with the game's own `favoritesmenu.swf` and with replacements that keep its `FavoritesMenu` and `FavoritesEntry` classes; no SWF is replaced, and StarUI isn't needed for it. The menu tints its icons itself, so the rules' colors don't show there.

Aid, throwables, food and apparel get the rules' icons. Weapons keep the game's silhouettes, unless an `[ItemIcons]` line or a tag from a rule file gives them an icon; powers, and items without an icon in the rules (or with only StarUI's own, `Tags.X` and the like), keep the game's. `bFavoritesIcons = 0` turns it off.

## Icon libraries

Every `.swf` file in `Data\Interface\StarUIInjector` is an icon library: when a menu opens, the plugin loads it into the application domain of StarUI's own icon library, where StarUI looks icon classes up by name. An icon is a class there that StarUI can build like its own: a sprite extending `M8r.Starfield.Gfx.IconBaseAdapt` (for StarUI's 64-unit grid) holding a white shape, which StarUI colors. `tools/icons` builds the plugin's library from shapely silhouettes (`python build_icons.py "<path>/StarUIInjectorSF Icons.swf"`), and the food library and its rule file from the SVG pictograms in `tools/icons/food` and the colors in its `Items.csv` (`python build_food.py <path>/Data`); other mods can ship their own library with classes in a package of their own.

The library of IconSortingTags' icons is written by `src/IstIcons.cpp`: a `DefineShape3` for each character's outline as it is in the font, a sprite placing it, and a class for the sprite, subclassing StarUI's `IconBaseAdapt` like the plugin's own icons.

To find an item's plugin and FormID, open the menu with `bProbeLog = 1`: the log lists every item its lists show.

## Settings

- **bHUDIcons** enables rollover icons by default. Set it to 0 to turn them off.
- **bFavoritesIcons** shows the rule files' icons in the game's favorites menu by default. Set it to 0 to keep the game's; setting it back to 1 takes effect the next time the game starts.

`Data\SFSE\Plugins\StarUIInjectorSF.ini`:

- `bEnabled`: 0 keeps the plugin from loading.
- `bProbeLog`: the first time each list of the inventory, container and barter menus shows items in a game session, log every item in it: its FormID, plugin and FormID within it, EditorID, name, StarUI's tag and the rule's tag. `iProbeLimit` caps the items logged per list.
- `bDebugLog` (on by default while the plugin is being tested): log every item the plugin retags and every EditorID pattern match, whether StarUI kept the new tag, and how lists were refreshed.
- `bIconSortingTags`: 0 leaves IconSortingTags' icons (`StarUIInjector.IST_XXXX`) out of the rule files, so the next class each rule names is used instead (the plugin's own icons, or StarUI's), and writes no library of them; the log says how many icons it took from IconSortingTags' fonts.
- `bNameIcons`: 0 turns the rule files' name icons off (for a game without IconSortingTags' fonts, say); `iMaxNameIcons` (4) is the most icons after one name, and `iNameIconSpacing` (4) the space after each icon, in pixels.
- `bColorPicker`: 0 turns the color picker off. `iColorPickerKey` is its key, as a Windows virtual-key code (`0x72`, F3, by default; `0x71` is F2, `0x74` F5 and so on). `sColorPalette` is its colors, `RRGGBB` separated by commas, filling a grid 4 cells wide left to right and top to bottom after the first cell, the usual color (fifteen make a 4 by 4 grid; up to 24).
- `bKeepGroupsWeapons`, `bKeepGroupsSpacesuits`, `bKeepGroupsPacks`, `bKeepGroupsHelmets`, `bKeepGroupsApparel`, `bKeepGroupsThrowables`, `bKeepGroupsAmmo`, `bKeepGroupsAid`, `bKeepGroupsNotes`, `bKeepGroupsResources`, `bKeepGroupsMisc`: 1 (the default) keeps items with icons or colors of their own in their tags' sidebar groups in that category; 0 makes each such icon or color a group of its own (see "Sidebar groups").
- `bHUDLootList`: 0 leaves StarUI HUD's loot list alone; 1 (the default) gives its items their tags, icons and colors too.
- `bHUDCrosshair`: 0 leaves StarUI HUD's item under the crosshair alone; 1 (the default) gives it its own icon and color in StarUI HUD's tag label (its name above the prompt) and item card too, the icon its row would show in StarUI's lists.
- `bPatchStarUIParser`: patch StarUI's movies in memory as the game loads them, so StarUI's own parser asks the plugin for each item's tag, and its rows draw each item's own icon (see "How it works"). `sPatchedMovies` lists the movies by file name; the default is StarUI's six menus (inventory, container and barter, each also in `_lrg`) and StarUI HUD's rollover activation widget, which holds its loot list, tag label and item card (`hudrolloveractivationwidget`, also in `_lrg`, under both the `.gfx` and the `.swf` name).

With [OSF Settings](https://github.com/ozooma10/osf-settings-slim) installed, all of these but `bEnabled` are on its page for StarUI Injector (`Data\SFSE\Plugins\OSF\Settings\schemas\staruiinjector-sf.json`), with the color picker's key as a key setting; the INI is then only what the plugin starts with. Changes apply at once, except `bIconSortingTags`, `bPatchStarUIParser` and `sPatchedMovies`, which shape what the plugin sets up as the game starts and apply the next time it starts. OSF Settings keeps its values in `Documents\My Games\Starfield\OSF\Settings\staruiinjector-sf.json`.

The log is `StarUIInjectorSF.log` in `Documents\My Games\Starfield\SFSE\Logs`.

## How it works

### StarUI's parser asks the plugin

StarUI tags each entry of a list with its parser, `ItemParserFormId.parseItemEntries`, when the list gets its entries. With `bPatchStarUIParser`, the plugin patches that parser in memory as the game loads StarUI's menu movies: the game opens every movie through `BSScaleformFileOpener`, whose `OpenFileEx` reads the whole file into a Scaleform memory file, and the plugin, hooked in there, points that memory file at a patched copy of the movie (built once per session and kept in memory; nothing is written to disk). The patched parser, right after it creates an entry's `ParsedItem`, calls a function the plugin puts in StarUI's tag table (`tagsToClass.__starUIInjectorTag`) with the item's FormID; when the plugin answers with a tag, the parser skips its own guesses. So items with rules have their own tag from the moment StarUI sees them, and StarUI filters, sorts and draws them with it. Then, just before the parser looks up the definition of the entry's tag, whoever chose it, it calls a second function (`tagsToClass.__starUIInjectorFinish`) with the FormID, the tag, the table and the entry: the plugin adds the entry's name icons (`entry._starUI_sName`), and for an item an `[ItemIcons]`, variant or color rule names it answers with the item's copy of its tag, which it adds to the table the first time (the same definition, with the variant's icon class and the color). The parser puts that answer on the entry (`entry._starUIInjectorIconTag`) and leaves the item's tag as it is.

StarUI groups and filters its sidebar by the items' tags, and each row draws its item's icon from the same tag (`tagHolder.setTagIcon(entry._starUIParsed)`, in `InvItemColed.updateCols`). The patch changes that one call so that a row draws the item's own copy instead when it has one: a `ParsedItem` made from `entry._starUIInjectorIconTag`, kept on the entry (`entry._starUIInjectorIcon`) and made again when the tag changes. So an item with an icon or color of its own still counts, filters and sorts under its tag, and the sidebar shows the tag's own icon for its group, while its row shows its own. The second function also gets the entry's `ParsedItem`: for an item in a category whose groups aren't kept (by the entry's `iFilterFlag`, checked in the order StarUI's parser checks it), the plugin puts the copy in its tag instead (`parsed.tag`), and answers nothing.

The patch is a few instructions inserted at two places in the parser and at one in the rows, found by the code around them; whatever StarUI version is installed is the one patched. A movie whose rows aren't where the patch expects gets the parser patch alone, and there an item's copy takes the place of its tag, as a sidebar group of its own. If the parser doesn't look the way the patch expects (a StarUI update rewrote it), the movie is left as it is, the log says so, and the plugin falls back on the rest of this section. `tools/swfpatch` runs the same patch on files, for testing (`g++ -std=c++20 -Isrc tools/swfpatch/main.cpp src/SwfPatch.cpp -lz`).

### Tags after StarUI's

Without the patch, StarUI tags each entry of a list once, when the list gets its entries (`entry._starUIParsed`, with the tag and the tag's definition), and each row draws its icon from that tag. When one of the three menus is open, the plugin finds StarUI's tag table (`M8r.Starfield.Model.FormTags.tagsToClass`), loads its icon libraries (see above), and adds the rule files' tags to the table, each with the first of its classes the menu has.

It then finds the menu's lists (the game's `BSScrollingContainer` with StarUI's hook object, `mod`) and follows the menu's item data: a menu gets its items through `Shared.AS3.Data.BSUIDataManager.Subscribe(name, handler)` (`PlayerInventoryData` in the inventory, `ContainerInventoryData` and the like in the container and barter menus), and on each update its handler hands the list the new entries, StarUI tags them and the list draws. The plugin subscribes a native function to the same data after the menu has; its function runs right after the menu's, in the same dispatch, before the frame is shown. It sets the rule tags on every item in the menu's data (`PlayerInventoryData.aItems` and the like) and has the list update itself through its public `UpdateContainerRect`, which rebuilds StarUI's subcategory sidebar and redraws the rows, so StarUI's own icons for those items never reach the screen.

As a fallback (if the data can't be followed), for the menu's first fill (before the plugin is set up) and as a safety net, it also checks the entries a list shows (`entryCount`, `GetDataForEntry`; the list's entry arrays are protected, out of a native plugin's reach) when they change and every half second, and if it changes a tag, it has the list update itself through its public `UpdateContainerRect`. An item's copy of its tag (its own icon or color) goes on the entry for the patched rows, as the patched parser puts it; in a menu whose rows aren't patched, it takes the place of the item's tag. This all happens on the thread that advances the menus. In a menu without StarUI's tag table, the inventory integration does nothing.

### The favorites menu

`src/Favorites.cpp` works without StarUI. The menu shows an icon by loading `<sDirectory>.swf` and creating the class `<sImageName>` in it, which must be a `MovieClip`; the icon libraries' classes extend StarUI's icon base class, which only StarUI's menus have. So when the game starts, the plugin writes a copy of each library, with the same shapes and class names on `flash.display.MovieClip`, to `Data\Interface\StarUIInjector\Favorites` (`IstIcons::MovieClips`; only when it changed). When the menu opens and after each update of its data (`FavoritesData`), it calls the menu's public `GetEntryClip(slot).LoadIcon(entry)` with an entry that names one of those classes. The data has no FormIDs, so the item in a slot comes from the player's inventory (`BGSInventoryItem`'s byte at 0x24, the favorites slot). A library that doesn't load gets its items the game's icons back.

### StarUI HUD's loot list

StarUI HUD's loot list (in its `hudrolloveractivationwidget.gfx`, which the HUD menu imports) tags its entries with the same parser as StarUI Inventory's menus, `ItemParserFormId.parseItemEntries`, as it draws them. The parser patch handles that movie too: Scaleform's own GFX format is the SWF format under another name, and the patch keeps the movie uncompressed as StarUI HUD ships it. In the HUD menu, the plugin finds StarUI's tag table (its classes are the HUD movie's, through the import), loads its icon libraries next to StarUI HUD's (`StarUI HUD Icons.swf`, which has StarUI's icon classes), adds the rule files' tags and puts its functions in the table; the loot list then asks it for each item it shows, and its rows (`LootListEntry.updateCols`) draw the items' own icons, patched like the menus' rows. Lists aren't followed or retagged in the HUD.

### StarUI HUD's item under the crosshair

StarUI HUD's tag label (the item's name above the activation prompt, `TagLabel.setItemData`) and item card (`ModRollItemCard.eventApplyData`) parse the game's data for a single item by its name (`ItemParserName.parseItem`), not its FormID, and draw its icon with `setTagIcon`. The parser patch makes each of those two calls ask the plugin first (`tagsToClass["__starUIInjectorItem"](data, parsed, tagsToClass)`); an answer becomes a ParsedItem of its own for the icon, and StarUI's ParsedItem keeps its tag, which StarUI HUD also reads for other things (a `junk` item's dimmed label, the guard against picking up a `mine`). The game's data for the item under the crosshair has its name but no FormID, so the plugin takes the base object of the reference the player is looking at (the view caster's activation target, else its second target) whose name fits the one shown (the same, or one holding the other, as a weapon's "Calibrated Grendel" holds "Grendel"); with no such reference, StarUI's icon stays. The item card of a container's item gets the loot list entry, with its FormID. The answer is what the item's row shows in StarUI's lists: its own copy of its tag (`[ItemIcons]`, `[Variants]`, `[Colors]`, a color picked in a menu), else its rule tag.

### The color picker

The plugin reads the picker's key once a frame (only while the game's window is in front). The item under the cursor is the selected entry of the list under the cursor (`selectedEntry`, which the list sets as the cursor moves over its rows). The grid is built from the plugin with the menu's own classes (`flash.display.Sprite`, drawn through `graphics`) and added on top of the menu, over a nearly transparent sprite that covers the screen and closes it when clicked. Each cell holds the icon StarUI gives the item's tag (`FormTags.getIconByTag`, uncolored), tinted the way StarUI tints its icons (a `ColorTransform` that multiplies white by the color). A click on a cell sets the item's color, saves `UserColors.ini`, takes the copy of its tag off each of the item's entries and tags it again, then has the lists update (`UpdateContainerRect`).

## Build

Needs Visual Studio 2026 (C++ desktop workload) and [xmake](https://xmake.io) 3.0 or later. Put [OSF's fork of CommonLibSF](https://github.com/ozooma10/commonlibsf) (commit `42425651185684675b7d31d503f1b38eeb6753d3`) next to this folder, as `../commonlibsf`, then:

```
xmake config --mode=releasedbg
xmake build
```

The build copies `StarUIInjectorSF.dll` and its `.pdb` to `dist/Data/SFSE/Plugins`, so `dist/Data` is the whole mod. Every push to `main` is built by GitHub Actions; a new version in `xmake.lua` is published as a release.

## Credits

The icons the `IST_XXXX` classes show are IconSortingTags' (by its author, on [Nexus Mods](https://www.nexusmods.com/starfield/mods/312)), read from its fonts on the player's machine; most of `Misc.ini`'s rules follow its `HeaderRules.txt`. The aid items' and melee weapons' icons are the plugin's own drawings of their models in Starfield, after the pictures of them on the [Starfield Wiki](https://starfield.fandom.com), the [Fextralife Starfield Wiki](https://starfield.wiki.fextralife.com) and [StarfieldWiki.net](https://starfieldwiki.net) (which also gave the melee weapons' EditorIDs). The food and drink pictograms are original drawings made for the plugin, with [StarfieldDB](https://www.starfielddb.com/food/)'s pages and the items' model names as visual references.

## License

GPL-3.0 (`LICENSE`).
