#pragma once

// Data/SFSE/Plugins/StarUIInjectorSF.ini, and OSF Settings' page when it's installed (OSF.h).
namespace SUII
{
	// The game's item categories (the inventory's), by the flag each item's entry carries in
	// iFilterFlag, in the inventory's order; for the settings that go by category.
	struct Category
	{
		const char*   name;  // "Weapons": the INI's bKeepGroupsWeapons, OSF Settings' keepGroupsWeapons
		std::uint32_t flag;
	};
	inline constexpr std::array kCategories{ Category{ "Weapons", 2 }, Category{ "Spacesuits", 8 }, Category{ "Packs", 16 },
		Category{ "Helmets", 32 }, Category{ "Apparel", 64 }, Category{ "Throwables", 128 }, Category{ "Ammo", 4 }, Category{ "Aid", 256 },
		Category{ "Notes", 512 }, Category{ "Resources", 1024 }, Category{ "Misc", 4096 } };

	// The index in kCategories of an entry's category, by its iFilterFlag, the flags checked in
	// StarUI's parser's order (aid first); nullopt for none of them.
	std::optional<std::size_t> CategoryOf(std::uint32_t a_filterFlag);

	struct Settings
	{
		bool          hudIcons{ true };
		bool          favoritesIcons{ true };  // the rules' icons in the game's favorites menu (Favorites.h)
		bool          enabled{ true };
		bool          probeLog{ true };   // log what StarUI shows for each item, the first time each menu opens
		std::uint32_t probeLimit{ 400 };  // at most this many items per menu in that log
		bool          debugLog{ true };  // log every retagged item and every list refresh

		// Patch StarUI's movies in memory as the game loads them, so StarUI's parser asks the plugin for
		// tags (MoviePatch.h); the movies by file name, lower case: StarUI Inventory's menus, and StarUI
		// HUD's rollover activation widget (its loot list), by both the names a movie may be asked for.
		// The movie hook reads these on whatever thread loads a movie: through PatchesMovie/SetMovies.
		bool                     patchStarUIParser{ true };
		std::vector<std::string> patchedMovies{ "inventorymenu.swf", "inventorymenu_lrg.swf", "containermenu.swf", "containermenu_lrg.swf",
			"bartermenu.swf", "bartermenu_lrg.swf", "hudrolloveractivationwidget.gfx", "hudrolloveractivationwidget_lrg.gfx",
			"hudrolloveractivationwidget.swf", "hudrolloveractivationwidget_lrg.swf" };

		// Give items their tags in StarUI HUD's loot list too (the list of a container you look at).
		bool hudLootList{ true };
		// Give the item under the crosshair its icon in StarUI HUD's tag label and item card too.
		bool hudCrosshair{ true };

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
		// colors and saves the one clicked to Data/SFSE/Plugins/StarUIInjector/UserColors.ini. The
		// palette: reds to violets, pink, brown, beige, olive, then white, grays and a near black (a true
		// black icon vanishes on StarUI's dark rows).
		bool                       colorPicker{ true };
		std::uint32_t              colorPickerKey{ 0x72 };  // a Windows virtual-key code: F3
		std::vector<std::uint32_t> colorPalette{ 0xDC2840, 0xF08A3C, 0xF2C438, 0x8CD860, 0x3EC6C0, 0x4C8DF0, 0xB07CF0, 0xF08890, 0xA0704A,
			0xC8B48C, 0x9AA650, 0xFFFFFF, 0xB4B8BC, 0x6E7378, 0x3C3E44 };

		// By category: whether an item with an icon or color of its own (a variant, an [ItemIcons] line,
		// a color) stays in its tag's group in StarUI's sidebar, only its rows showing its own icon
		// (this needs StarUI's rows patched), or gets its own copy of the tag in the tag's place, a
		// sidebar group of its own.
		std::array<bool, kCategories.size()> keepGroups = [] {
			std::array<bool, kCategories.size()> all{};
			all.fill(true);
			return all;
		}();

		// Whether an entry with that iFilterFlag keeps its group (true for a category not listed).
		bool KeepsGroups(std::uint32_t a_filterFlag) const
		{
			const auto category = CategoryOf(a_filterFlag);
			return !category || keepGroups[*category];
		}

		static Settings& Get()
		{
			static Settings settings;
			return settings;
		}

		void Load();

		// Whether to patch a movie, by its file name in lower case.
		bool PatchesMovie(std::string_view a_name) const;
		void SetMovies(bool a_patch, std::vector<std::string> a_movies);

	private:
		mutable std::mutex moviesLock;
	};

	std::string Trim(std::string_view a_text);
	std::string Lower(std::string_view a_text);

	// "a.swf, b.gfx": the file names, lower case.
	std::vector<std::string> ParseMovies(std::string_view a_text);

	// "RRGGBB, RRGGBB, ...": the colors (up to 24), or nullopt with none; a_what names the setting for
	// the log.
	std::optional<std::vector<std::uint32_t>> ParsePalette(std::string_view a_text, std::string_view a_what);
}
