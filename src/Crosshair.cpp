#include "Crosshair.h"

#include "GameIDs.h"
#include "Rules.h"

namespace SUII::Crosshair
{
	namespace
	{
		using PickRef = std::uint32_t* (*)(void*, std::uint32_t*);

		std::uint32_t InvalidHandle()
		{
			static REL::Relocation<std::uint32_t*> value{ GameID::InvalidRefHandle };
			return *value;
		}

		// The base object's FormID of the reference a pick function names; 0 for none.
		std::uint32_t PickedBase(PickRef a_pick)
		{
			static REL::Relocation<void**> viewCaster{ GameID::ViewCaster };
			void* const                    caster = *viewCaster;
			if (!caster) {
				return 0;
			}
			std::uint32_t handle = 0;
			a_pick(caster, &handle);
			if (handle == 0 || handle == InvalidHandle()) {
				return 0;
			}
			static REL::Relocation<void* (*)(RE::TESObjectREFR**, const std::uint32_t*)> getSmartPointer{ GameID::GetSmartPointer };
			RE::TESObjectREFR* ref = nullptr;
			getSmartPointer(&ref, &handle);
			if (!ref) {
				return 0;
			}
			const auto* base = ref->data.objectReference.get();
			const auto  id = base ? base->GetFormID() : 0;
			static REL::Relocation<std::uint64_t (*)(const RE::TESObjectREFR*)> decRef{ GameID::TESForm_DecRefCount };
			decRef(ref);
			return id;
		}

		std::string Lower(std::string_view a_text)
		{
			std::string out(a_text);
			std::ranges::transform(out, out.begin(), [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
			return out;
		}

		bool NameFits(std::string_view a_shown, std::uint32_t a_formID)
		{
			const auto own = Lower(Rules::Name(a_formID));
			const auto shown = Lower(a_shown);
			if (own.empty() || shown.empty()) {
				return false;
			}
			return shown.find(own) != std::string::npos || own.find(shown) != std::string::npos;
		}
	}

	std::optional<std::uint32_t> ItemFormID(std::string_view a_shown)
	{
		static REL::Relocation<PickRef> activate{ GameID::ViewCaster_GetActivatePickRef };
		static REL::Relocation<PickRef> second{ GameID::ViewCaster_GetSecondPickRef };
		for (const PickRef pick : { activate.get(), second.get() }) {
			if (const auto id = PickedBase(pick); id && NameFits(a_shown, id)) {
				return id;
			}
		}
		return std::nullopt;
	}
}
