#pragma once

namespace RE
{
	class UI;
}

// The rule files' icons in the game's favorites menu (the quick-select wheel), whatever movie it comes
// from: vanilla's, or a mod's that keeps the game's FavoritesMenu and FavoritesEntry classes.
//
// The menu shows an icon by loading "<sDirectory>.swf" and creating the class <sImageName> in it, a
// MovieClip, so the plugin writes a copy of each icon library whose classes are MovieClips
// (IstIcons::MovieClips) to Data/Interface/StarUIInjector/Favorites, and hands the menu's own
// FavoritesEntry.LoadIcon an entry that names one of them. The menu tints its icons itself, so the
// rules' colors don't show there.
//
// The menu's data doesn't say which item a slot holds: the plugin finds it in the player's inventory
// (BGSInventoryItem::unk24, the item's favorites slot). Powers, and items no rule has an icon for, keep
// the game's icon; so do weapons, but for those with an [ItemIcons] line or a tag from the rules.
namespace SUII::Favorites
{
	// Writes the copies of the icon libraries (only what changed). Call after Rules::Load.
	void Prepare();

	// Once a frame, on the thread that advances the menus.
	void Update(RE::UI* a_ui);
}
