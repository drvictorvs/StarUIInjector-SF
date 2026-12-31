#pragma once

// Gives items the tags the rule files ask for, in StarUI Inventory's inventory, container and barter
// menus. StarUI tags each list entry once (entry._starUIParsed = { tag, tagDef }) and each row draws
// its icon from that tag. The plugin adds the rule files' tags to StarUI's table
// (M8r.Starfield.Model.FormTags.tagsToClass), then sets the tag of each entry a rule names and has the
// list redraw. Nothing of StarUI's is replaced; without StarUI the list integration does nothing. HUD icons are independent.
namespace SUII::Injector
{
	// Called every frame, after the game advances the menus.
	void Update();
}
