#pragma once

// Data/SFSE/Plugins/StarUIInjectorSF.ini
namespace SUII
{
	struct Settings
	{
		bool          enabled{ true };
		bool          probeLog{ true };   // log what StarUI shows for each item, the first time each menu opens
		std::uint32_t probeLimit{ 400 };  // at most this many items per menu in that log
		bool          debugLog{ true };  // log every retagged item and every list refresh

		// Patch StarUI's menu movies in memory as the game loads them, so StarUI's parser asks the
		// plugin for tags (MoviePatch.h); the movies by file name, lower case.
		bool                     patchStarUIParser{ true };
		std::vector<std::string> patchedMovies{ "inventorymenu.swf", "inventorymenu_lrg.swf", "containermenu.swf", "containermenu_lrg.swf",
			"bartermenu.swf", "bartermenu_lrg.swf" };

		// Small icons after item names ([NameIcons] in the rule files), at most this many per item. The
		// rule files' icons are characters of IconSortingTags' fonts (its fonts_*.gfx must be installed).
		bool          nameIcons{ true };

		// Use IconSortingTags' icons (StarUIInjector.IST_XXXX, an icon library the plugin writes from
		// IconSortingTags' fonts, see IstIcons.h) where the rule files name them; off, the next class on
		// each rule stands in.
		bool iconSortingTags{ true };
		std::uint32_t maxNameIcons{ 4 };
		std::uint32_t nameIconSpacing{ 4 };  // pixels after each icon

		// The color picker: a key that, over an item in a StarUI menu, shows its icon in the palette's
		// colors and saves the one clicked to Data/SFSE/Plugins/StarUIInjector/UserColors.ini.
		bool                       colorPicker{ true };
		std::uint32_t              colorPickerKey{ 0x72 };  // a Windows virtual-key code: F3
		std::vector<std::uint32_t> colorPalette{ 0xDC2840, 0xF08A3C, 0xF2C438, 0xF08890, 0x8CD860, 0xB07CF0, 0x4C8DF0, 0x3EC6C0 };

		static Settings& Get()
		{
			static Settings settings;
			return settings;
		}

		void Load();
	};

	std::string Trim(std::string_view a_text);
	std::string Lower(std::string_view a_text);
}
