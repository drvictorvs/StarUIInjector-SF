#include "AddressCheck.h"
#include "Favorites.h"
#include "IstIcons.h"
#include "MenuTick.h"
#include "Hud.h"
#include "MoviePatch.h"
#include "OSF.h"
#include "Rules.h"
#include "Settings.h"

namespace
{
	bool g_active = false;

	void OnMessage(SFSE::MessagingInterface::Message* a_msg)
	{
		if (!a_msg || !g_active) {
			return;
		}
		if (a_msg->type == SFSE::MessagingInterface::kPostLoad) {
			// OSF Settings starts its services during its own plugin load; kPostLoad is the earliest the
			// plugin can reach them.
			SUII::OSF::Connect();
		} else if (a_msg->type == SFSE::MessagingInterface::kPostDataLoad) {
			SUII::OSF::ApplyChanges();  // OSF Settings' values, if they came in since kPostLoad
			// IconSortingTags' icons as an icon library, from its fonts, before the libraries are listed.
			SUII::IstIcons::Build();
			// The load order and the forms exist from here on: work out each rule's FormID.
			SUII::Rules::Load();
			// Copies of the icon libraries that the favorites menu can show.
			SUII::Favorites::Prepare();
			SUII::OSF::StartupDone();
			SUII::Hud::Initialize();
			REX::INFO("Ready");
		}
	}
}

SFSE_PLUGIN_LOAD(const SFSE::LoadInterface* a_sfse)
{
	// Two patched calls, 14 bytes of trampoline each.
	SFSE::Init(a_sfse, { .trampoline = true, .trampolineSize = 64 });

	REX::INFO("{} {} loading", SFSE::GetPluginName(), SFSE::GetPluginVersion().string());
	auto& settings = SUII::Settings::Get();
	settings.Load();
	if (!settings.enabled) {
		REX::INFO("Disabled (bEnabled = 0)");
		return true;
	}
	REX::INFO("Probe log {} (up to {} items per menu), debug log {}", settings.probeLog, settings.probeLimit, settings.debugLog);

	// Check every Address Library ID up front, so a missing one leaves the game untouched instead of
	// ending it.
	if (!SUII::Address::AllPresent()) {
		REX::ERROR("The plugin stays inactive: Address Library IDs are missing for this game version");
		return true;
	}
	if (!SUII::MenuTick::Install()) {
		REX::ERROR("The plugin stays inactive: the game's menu update isn't what this version expects");
		return true;
	}
	g_active = true;
	SUII::MoviePatch::Install();

	const auto* messaging = SFSE::GetMessagingInterface();
	if (!messaging || !messaging->RegisterListener(OnMessage)) {
		REX::ERROR("Could not register for SFSE messages: no rules will be read");
	}
	return true;
}
