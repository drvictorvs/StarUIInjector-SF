#pragma once

// StarUI's menu movies, patched in memory as the game loads them (SwfPatch.h has the patch).
//
// The game opens every Scaleform movie through BSScaleformFileOpener: its OpenFile (vtable slot 1)
// calls OpenFileEx (slot 3, ID 130812), which reads the whole file and wraps it in a
// ScaleformFile::MemoryFile (a Scaleform::MemoryFile that also keeps the buffer it reads from). The
// plugin replaces slot 3: it calls the game's OpenFileEx and, for the movies named in the INI, points
// the memory file at a patched copy of the movie that the plugin keeps for the rest of the session.
// Nothing is written to disk, and whatever StarUI version is installed is the one patched.
namespace SUII::MoviePatch
{
	// False, with the reason in the log, when the patch is off or the game isn't as expected; the rest
	// of the plugin works either way.
	bool Install();

	// Whether a movie whose file name starts with a_stem ("inventorymenu") was patched this session
	// with rows that draw the items' own icon tags (SwfPatch::kIconTagKey): then an item's own copy of
	// its tag goes there, and the item keeps its tag and its sidebar group.
	bool IconRows(std::string_view a_stem);
}
