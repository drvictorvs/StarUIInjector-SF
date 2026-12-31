#pragma once

#include <set>

// IconSortingTags' icons as icon classes for StarUI.
//
// IconSortingTags (Nexus Mods, Starfield mod 312) draws its icons as characters of the game's fonts,
// which it replaces (Data/Interface/fonts_en.gfx). Its icons aren't shipped with this plugin: when the
// game's data is loaded, the plugin reads the outlines of those characters from the fonts installed and
// writes an icon library of them, StarUIInjector.IST_XXXX for the character U+XXXX, that the menus
// load like the plugin's own (Data/Interface/StarUIInjector). Each icon is a sprite holding the
// character's outline, white, centered in StarUI's 64-unit grid like StarUI's own icons.
namespace SUII::IstIcons
{
	inline constexpr std::string_view kLibraryFile = "IconSortingTags Icons.swf";

	struct Library
	{
		std::vector<std::uint8_t> swf;    // the library, compressed (CWS)
		std::string               font;   // the font the outlines came from
		std::size_t               icons{ 0 };
		std::string               error;  // why there is no library
	};

	// Builds the library from a fonts_*.gfx (or .swf) file's bytes: a class for each private-use
	// character in a_only (every one, if a_only is null). Pure: no files, no game.
	Library Generate(std::span<const std::uint8_t> a_fonts, const std::set<std::uint32_t>* a_only = nullptr);

	// An icon library's copy for the game's favorites menu, which only shows icons that are MovieClips:
	// the same shapes and class names, on flash.display.MovieClip instead of StarUI's icon base class
	// (which that menu doesn't have). Pure, like Generate.
	struct Copy
	{
		std::vector<std::uint8_t> swf;
		std::vector<std::string>  classes;  // full names
		std::string               error;    // why there is no copy: "is ...", "has ...", after the file's name
	};
	Copy MovieClips(std::span<const std::uint8_t> a_library);

	// Reads Data/Interface/fonts_en.gfx and writes the library to Data/Interface/StarUIInjector, with
	// the icons the rule files name (StarUIInjector.IST_XXXX), if bIconSortingTags is on and the fonts
	// have IconSortingTags' icons; the file is rewritten only when it changes. Call before Rules::Load,
	// which lists the icon libraries.
	void Build();
}
