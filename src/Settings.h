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
