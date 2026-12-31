#pragma once

// The rule files: every .ini in Data/SFSE/Plugins/StarUIInjector, read in name order.
//
//   [Tags]
//   ; name = icon class [| fallback class ...], color (RRGGBB), sort
//   fuel = StarUIInjector.FuelCan | Tags.GasCylinder, F0A848, 112
//
//   [Items]
//   ; Plugin.esm|local FormID = tag (one from [Tags], or one of StarUI's own, such as rgas)
//   rbt_RealFuel_RE.esm|909 = fuel
//
//   [EditorIDs]
//   ; EditorID pattern = tag; * is any run of characters, ? any one; case doesn't matter
//   MOS_*_bottom* = pants
//
// StarUI's icons are written Tags.X, Cats.X, Icon.X or Rarity.X (StarUI's package, M8r.Starfield.Gfx,
// goes in front); any other class is written in full, such as StarUIInjector.Pants from the plugin's
// icon library. The first class that exists in the menu is used.
//
// An item's tag: its [Items] rule, else the first [EditorIDs] pattern its base form's EditorID matches.
namespace SUII::Rules
{
	struct Tag
	{
		std::string              name;
		std::vector<std::string> iconClasses;  // full class names, in order of preference
		std::uint32_t color{ 0xFFFFFF };
		std::int32_t  sort{ 500 };
		std::string              source;  // the rule file, for the log
	};

	// Reads the rule files and works out each item's FormID in this load order. Call once the game's
	// data is loaded (kPostDataLoad).
	void Load();

	// HUD rules use the base record and a lower-case record signature.
	std::string HudIcon(std::uint32_t a_id, std::string_view a_type, std::string_view a_editorID);

	// The tag for a base form, or nullptr. EditorID matches are worked out once per form and kept.
	const std::string* TagFor(std::uint32_t a_formID);

	// The form's EditorID, or "".
	std::string EditorID(std::uint32_t a_formID);

	// The icon libraries to load into StarUI's menus: every .swf in Data/Interface/StarUIInjector,
	// in name order (file names only).
	const std::vector<std::string>& IconLibraries();

	std::size_t PatternCount();

	const std::vector<Tag>& Tags();

	std::size_t ItemCount();

	// "Plugin.esm|909" for a FormID in this load order, for the log.
	std::string Describe(std::uint32_t a_formID);
}
