#include "MenuTick.h"

#include "GameIDs.h"
#include "Injector.h"

namespace SUII::MenuTick
{
	namespace
	{
		using Advance = void (*)(void* a_ui, void* a_arg2, void* a_arg3);

		// What each call site called before the plugin: the game's function, or another mod's hook on
		// the same call (Workshop Plus SF hooks the same two calls), which then still runs.
		Advance g_nextA{ nullptr };
		Advance g_nextB{ nullptr };

		void AdvanceMenusA(void* a_ui, void* a_arg2, void* a_arg3)
		{
			g_nextA(a_ui, a_arg2, a_arg3);
			Injector::Update();
		}

		void AdvanceMenusB(void* a_ui, void* a_arg2, void* a_arg3)
		{
			g_nextB(a_ui, a_arg2, a_arg3);
			Injector::Update();
		}

		// The call's current target, or 0 if the site isn't a call. A target other than the game's
		// function means another mod hooks the same call; the plugin calls through it.
		std::uintptr_t CallTarget(const GameID::CallSite& a_site)
		{
			const auto   address = a_site.function.address() + a_site.offset;
			const auto*  bytes = reinterpret_cast<const std::uint8_t*>(address);
			std::int32_t rel = 0;
			std::memcpy(&rel, bytes + 1, sizeof(rel));
			if (bytes[0] != 0xE8) {
				REX::ERROR("The {} site (ID {} + {:#X}) is not a call", a_site.name, a_site.function.id(), a_site.offset);
				return 0;
			}
			const auto target = address + 5 + rel;
			if (target != GameID::AdvanceMenus.address()) {
				REX::INFO("The {} call (ID {} + {:#X}) goes to {:#X}, not the game's function (ID {}): another mod hooks it; the plugin calls through it",
					a_site.name, a_site.function.id(), a_site.offset, target, GameID::AdvanceMenus.id());
			}
			return target;
		}
	}

	bool Install()
	{
		const auto targetA = CallTarget(GameID::kAdvanceMenusA);
		const auto targetB = CallTarget(GameID::kAdvanceMenusB);
		if (!targetA || !targetB) {
			return false;
		}
		g_nextA = reinterpret_cast<Advance>(targetA);
		g_nextB = reinterpret_cast<Advance>(targetB);
		auto& trampoline = REL::GetTrampoline();
		trampoline.write_call<5>(GameID::kAdvanceMenusA.function.address() + GameID::kAdvanceMenusA.offset, &AdvanceMenusA);
		trampoline.write_call<5>(GameID::kAdvanceMenusB.function.address() + GameID::kAdvanceMenusB.offset, &AdvanceMenusB);
		REX::INFO("Menu hook installed");
		return true;
	}
}
