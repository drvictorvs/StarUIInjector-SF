#pragma once

// A per-frame call right after the game advances its menus, on the thread that advances their movies
// (the only one that may touch a menu's Scaleform objects).
namespace SUII::MenuTick
{
	// Patches the main loop's two calls that advance the menus, calling through whatever they called
	// (the game's function or another mod's hook). Checks both first; patches nothing if either differs.
	bool Install();
}
