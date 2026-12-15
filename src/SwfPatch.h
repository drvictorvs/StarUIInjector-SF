#pragma once

// Patches StarUI Inventory's menu SWFs in memory so StarUI's parser asks the plugin for item tags.
// No game code here: it builds and is tested on its own (tools/swfpatch).

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace SUII::SwfPatch
{
	// The key StarUI's patched parser reads in FormTags.tagsToClass: the plugin's function.
	inline constexpr const char* kAskKey = "__starUIInjectorTag";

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
	// `parsed.tagDef = tagsToClass[parsed.tag]`. Every anchor is checked; anything unexpected leaves
	// the movie as it is.
	Result PatchStarUIParser(std::span<const std::uint8_t> a_swf);
}
