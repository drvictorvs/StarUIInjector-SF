#pragma once

// Address Library IDs the plugin uses besides CommonLibSF's own (Starfield 1.16.244).
namespace SUII::GameID
{
	// A call to patch: the function containing it and the call's offset in it.
	struct CallSite
	{
		REL::ID     function;
		std::size_t offset;
		const char* name;
	};

	// UI::AdvanceActiveMenus: advances every open menu's movie. The main loop's UI update (ID 99438)
	// calls it twice; the plugin runs right after each call, on the thread that advances the movies,
	// the only one that may touch a menu's Scaleform objects (same hook as Workshop Plus SF).
	inline constexpr REL::ID  AdvanceMenus{ 130455 };
	inline constexpr CallSite kAdvanceMenusA{ REL::ID(99438), 0x228, "menu update A" };
	inline constexpr CallSite kAdvanceMenusB{ REL::ID(99438), 0x2A1, "menu update B" };
}
