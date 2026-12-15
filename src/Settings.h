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
