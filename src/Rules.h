#pragma once

// The rule files: every .ini in Data/SFSE/Plugins/StarUIInjector, read in name order.
//
//   [Tags]
//   ; name = icon class, color (RRGGBB), sort
//   fuel = Tags.GasCylinder, F0A848, 112
//
//   [Items]
//   ; Plugin.esm|local FormID = tag (one from [Tags], or one of StarUI's own, such as rgas)
//   rbt_RealFuel_RE.esm|909 = fuel
//
// A short icon class ("Tags.GasCylinder") gets StarUI's package, M8r.Starfield.Gfx, in front.
namespace SUII::Rules
{
	struct Tag
	{
		std::string   name;
		std::string   iconClass;
		std::uint32_t color{ 0xFFFFFF };
		std::int32_t  sort{ 500 };
		std::string   source;  // the rule file, for the log
	};

	// Reads the rule files and works out each item's FormID in this load order. Call once the game's
	// data is loaded (kPostDataLoad).
	void Load();

	// The tag for a base form, or nullptr.
	const std::string* TagFor(std::uint32_t a_formID);

	const std::vector<Tag>& Tags();

	std::size_t ItemCount();

	// "Plugin.esm|909" for a FormID in this load order, for the log.
	std::string Describe(std::uint32_t a_formID);
}
