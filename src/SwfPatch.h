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
	//         finish = finish(entry.uFormID, parsed.tag, tagsToClass, entry);
	//         if (finish) parsed.tag = finish;
	//     }
	//
	// Every anchor is checked; anything unexpected leaves the movie as it is.
	Result PatchStarUIParser(std::span<const std::uint8_t> a_swf);
}
