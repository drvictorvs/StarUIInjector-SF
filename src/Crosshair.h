#pragma once

// The item under the crosshair, for StarUI HUD's tag label and item card: the game's data for them
// names the item but carries no FormID.

namespace SUII::Crosshair
{
	// The FormID of the base object of the reference the player is looking at (the activation target,
	// else the view caster's second target) whose name fits a_shown, the name the HUD shows: the same,
	// or one holding the other (a weapon's "Calibrated Grendel" is a "Grendel"). Nothing when neither
	// target fits, so another object is never taken for it.
	std::optional<std::uint32_t> ItemFormID(std::string_view a_shown);
}
