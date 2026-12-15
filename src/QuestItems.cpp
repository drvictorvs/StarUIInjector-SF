#include "QuestItems.h"

#include "GameIDs.h"
#include "Settings.h"

namespace SUII::QuestItems
{
	namespace
	{
		using Clock = std::chrono::steady_clock;

		std::mutex                        g_lock;
		std::unordered_set<std::uint32_t> g_items;
		Clock::time_point                 g_built{};
		bool                              g_logged{ false };

		bool HasQuestObjectAlias(RE::ExtraDataList* a_extra)
		{
			using func_t = bool (*)(RE::ExtraDataList*);
			static REL::Relocation<func_t> func{ GameID::HasQuestObjectAlias };
			return a_extra && func(a_extra);
		}

		void Rebuild()
		{
			g_items.clear();
			auto* player = RE::PlayerCharacter::GetSingleton();
			if (!player) {
				return;
			}
			player->ForEachInventoryItem([](const RE::BGSInventoryItem& a_item) {
				for (const auto& stack : a_item.stacks) {
					if (HasQuestObjectAlias(stack.extra.get())) {
						g_items.insert(a_item.object->GetFormID());
						break;
					}
				}
				return RE::BSContainer::ForEachResult::kContinue;
			});
			if (!g_logged && Settings::Get().debugLog) {
				g_logged = true;
				REX::INFO("Quest items the player carries: {}", g_items.size());
			}
		}
	}

	bool Contains(std::uint32_t a_formID)
	{
		const std::scoped_lock lock(g_lock);
		const auto             now = Clock::now();
		if (now - g_built > std::chrono::milliseconds(500)) {
			Rebuild();
			g_built = now;
		}
		return g_items.contains(a_formID);
	}
}
