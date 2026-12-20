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

	// Scaleform file loading (MoviePatch.h). BSScaleformFileOpener's OpenFile (vtable slot 1) calls
	// OpenFileEx (slot 3), which reads the whole file and returns a ScaleformFile::MemoryFile.
	inline constexpr REL::ID     FileOpenerVTable{ 475669 };           // .?AVBSScaleformFileOpener@@
	inline constexpr std::size_t kOpenFileExSlot = 3;
	inline constexpr REL::ID     FileOpener_OpenFileEx{ 130812 };
	inline constexpr REL::ID     BethesdaMemoryFileVTable{ 475667 };   // .?AVMemoryFile@ScaleformFile@@
	inline constexpr REL::ID     ScaleformMemoryFileVTable{ 304105 };  // .?AVMemoryFile@Scaleform@@

	// ExtraDataList::HasQuestObjectAlias (QuestItems.h): what Papyrus' ObjectReference.IsQuestItem
	// (native function 118367) calls with the reference's extra data. True if an alias on it, or on the
	// persistent reference it points to, has the quest object flag.
	inline constexpr REL::ID HasQuestObjectAlias{ 45044 };

	// The item under the crosshair (Crosshair.h), as DropOverhaul-SF reads it (confirmed in game there).
	// ViewCaster* (global pointer to the static ViewCaster): what the player is looking at, the target
	// the HUD's activation prompt shows.
	inline constexpr REL::ID ViewCaster{ 938422 };
	// ObjectRefHandle* (ViewCaster*, ObjectRefHandle* out): the activation target (ViewCaster + 0x10),
	// read under the ViewCaster's lock; and the same for its second target (+0x14).
	inline constexpr REL::ID ViewCaster_GetActivatePickRef{ 82616 };
	inline constexpr REL::ID ViewCaster_GetSecondPickRef{ 82617 };
	// NiPointer<TESObjectREFR>& (NiPointer<TESObjectREFR>& out, const ObjectRefHandle& in), as
	// CommonLibSF's BSPointerHandleManagerInterface::GetSmartPointer; and TESForm::DecRefCount, to let go.
	inline constexpr REL::ID GetSmartPointer{ 35638 };
	inline constexpr REL::ID TESForm_DecRefCount{ 38742 };
	// std::uint32_t: the game's "no reference" handle, set at startup.
	inline constexpr REL::ID InvalidRefHandle{ 944496 };
}
