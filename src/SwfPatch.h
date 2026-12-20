#pragma once

// Patches StarUI's movies in memory (StarUI Inventory's menus, StarUI HUD's loot list; SWF or Scaleform GFX)
// so StarUI's parser asks the plugin for item tags.
// No game code here: it builds and is tested on its own (tools/swfpatch).

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace SUII::SwfPatch
{
	// The keys StarUI's patched parser reads in FormTags.tagsToClass: the plugin's functions.
	inline constexpr const char* kAskKey = "__starUIInjectorTag";      // the item's tag
	inline constexpr const char* kFinishKey = "__starUIInjectorFinish";  // the item's own copy of its tag, and its name

	// The keys StarUI's patched rows read on an entry: the tag whose icon and color the item's rows
	// show (the plugin's), and the ParsedItem the rows make from it (theirs).
	inline constexpr const char* kIconTagKey = "_starUIInjectorIconTag";
	inline constexpr const char* kIconKey = "_starUIInjectorIcon";

	// The key StarUI HUD's patched single-item views (the tag label under the crosshair, the item card)
	// read in FormTags.tagsToClass: the plugin's function that answers with the icon tag of the item
	// they show.
	inline constexpr const char* kItemKey = "__starUIInjectorItem";

	enum class Outcome
	{
		kPatched,         // swf holds the patched movie
		kAlreadyPatched,  // the movie already asks the plugin (a patched copy on disk); left as it is
		kNotStarUI,       // no StarUI parser in the movie; left as it is
		kFailed           // StarUI's parser, but not in a shape the patch knows; left as it is
	};

	struct Result
	{
		Outcome                   outcome{ Outcome::kFailed };
		std::vector<std::uint8_t> swf;  // with kPatched: the patched movie (CWS)
		std::string               message;
		bool                      iconRows{ false };   // with kPatched: its rows draw the items' own icon tags
		bool                      itemIcons{ false };  // with kPatched: its single-item views ask for their item's icon tag
	};

	// In ItemParserFormId.parseItemEntries, right after `parsed = new ParsedItem()`, inserts what
	// the compiler would make of:
	//
	//     var ask = tagsToClass["__starUIInjectorTag"];   // local 6, StarUI's temporary
	//     if (ask) {
	//         parsed.tag = ask(entry.uFormID);
	//         if (parsed.tag) goto tagDef;                  // past StarUI's own branches
	//     }
	//
	// where tagDef is StarUI's check after its branches, which with a tag set goes straight to
	// `parsed.tagDef = tagsToClass[parsed.tag]`. And just before that lookup, which every path now
	// goes through:
	//
	//     var finish = tagsToClass["__starUIInjectorFinish"];  // local 6 again
	//     if (finish) {
	//         entry._starUIInjectorIconTag = finish(entry.uFormID, parsed.tag, tagsToClass, entry, parsed);
	//     }
	//
	// so the item keeps its tag (StarUI's sidebar groups and filters by it) and the plugin's answer,
	// the item's own copy of the tag with its icon and color, goes to the item's rows (or the plugin,
	// for a category set to give such items sidebar groups of their own, puts it in parsed.tag itself): every
	// `tagHolder.setTagIcon(entry._starUIParsed as ParsedItem)` in the movie (InvItemColed.updateCols
	// in the menus, LootListEntry.updateCols in StarUI HUD's loot list) draws a ParsedItem made from
	// entry._starUIInjectorIconTag instead, when there is one (kept in entry._starUIInjectorIcon, and
	// made again when the tag changes). A movie with no such rows gets the parser patch alone, with
	// the answer going to parsed.tag: the item's copy of its tag replaces its tag, and is a sidebar
	// group of its own.
	//
	// StarUI HUD's views of a single item, the tag label under the crosshair (TagLabel.setItemData) and
	// the item card (ModRollItemCard.eventApplyData), parse the game's item data by name
	// (ItemParserName.parseItem, which the HUD also reads for "junk" and "mine") and draw its icon
	// with holder.setTagIcon(parsed). Each such call draws instead the ParsedItem made from
	// tagsToClass["__starUIInjectorItem"](data, parsed, tagsToClass), when the plugin answers with a
	// tag; parsed itself is left as it is.
	//
	// Every anchor is checked; anything unexpected leaves the movie as it is.
	Result PatchStarUIParser(std::span<const std::uint8_t> a_swf);
}
