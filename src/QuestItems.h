#pragma once

// Which items the player carries are quest items. The game knows per stack (an alias with the quest
// object flag in its extra data) and the menus' item data doesn't say, so the plugin asks the game
// for each stack in the player's inventory, the way Papyrus' IsQuestItem does.
namespace SUII::QuestItems
{
	// Whether the player carries a quest item with this base form. The set is rebuilt at most twice
	// a second, on the thread that asks (the one that advances the menus).
	bool Contains(std::uint32_t a_formID);
}
