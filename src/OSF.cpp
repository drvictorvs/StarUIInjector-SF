#include "OSF.h"

#include "Settings.h"

#include "vendor/OSFSettings.h"

namespace SUII::OSF
{
	namespace
	{
		using OSFSettings::API::Status;

		OSFSettings::API::Client g_settings;
		std::atomic<bool>        g_dirty{ false };
		bool                     g_connected{ false };
		bool                     g_starting{ true };  // until the plugin has set itself up
		bool                     g_restartLogged{ false };

		void Warn(const char* a_key, Status a_status)
		{
			REX::WARN("OSF Settings: could not read {} (status {}); keeping its value", a_key, std::to_underlying(a_status));
		}

		void ReadBool(const char* a_key, bool& a_value)
		{
			bool value = a_value;
			if (const auto status = g_settings.GetBool(kModID, a_key, &value); status == Status::Ok) {
				a_value = value;
			} else {
				Warn(a_key, status);
			}
		}

		void ReadUInt(const char* a_key, std::uint32_t& a_value)
		{
			std::int64_t value = a_value;
			if (const auto status = g_settings.GetInt(kModID, a_key, &value); status == Status::Ok) {
				a_value = static_cast<std::uint32_t>(std::clamp<std::int64_t>(value, 0, 100000));
			} else {
				Warn(a_key, status);
			}
		}

		void ReadKey(const char* a_key, std::uint32_t& a_value)
		{
			std::uint32_t value = a_value;
			if (const auto status = g_settings.GetKey(kModID, a_key, &value); status == Status::Ok) {
				a_value = value == OSFSettings::API::kUnboundKey ? 0 : value;  // 0: no key
			} else {
				Warn(a_key, status);
			}
		}

		std::optional<std::string> ReadString(const char* a_key)
		{
			std::string value;
			if (const auto status = g_settings.GetString(kModID, a_key, value); status != Status::Ok) {
				Warn(a_key, status);
				return std::nullopt;
			}
			return value;
		}

		void Read()
		{
			auto& s = Settings::Get();
			ReadBool("probeLog", s.probeLog);
			ReadUInt("probeLimit", s.probeLimit);
			ReadBool("debugLog", s.debugLog);
			ReadBool("nameIcons", s.nameIcons);
			ReadUInt("maxNameIcons", s.maxNameIcons);
			ReadUInt("nameIconSpacing", s.nameIconSpacing);
			ReadBool("colorPicker", s.colorPicker);
			ReadKey("colorPickerKey", s.colorPickerKey);
			if (const auto palette = ReadString("colorPalette")) {
				if (auto colors = ParsePalette(*palette, "OSF Settings' color palette")) {
					s.colorPalette = std::move(*colors);
				}
			}
			ReadBool("hudIcons", s.hudIcons);
			ReadBool("favoritesIcons", s.favoritesIcons);
			ReadBool("hudLootList", s.hudLootList);
			ReadBool("hudCrosshair", s.hudCrosshair);
			std::string ownGroups;
			for (std::size_t i = 0; i < kCategories.size(); ++i) {
				ReadBool(("keepGroups" + std::string(kCategories[i].name)).c_str(), s.keepGroups[i]);
				if (!s.keepGroups[i]) {
					ownGroups += (ownGroups.empty() ? "" : ", ") + std::string(kCategories[i].name);
				}
			}

			// What the plugin sets up while the game starts.
			bool iconSortingTags = s.iconSortingTags;
			bool patch = s.patchStarUIParser;
			ReadBool("iconSortingTags", iconSortingTags);
			ReadBool("patchStarUIParser", patch);
			auto movies = s.patchedMovies;  // only this thread writes them
			if (const auto text = ReadString("patchedMovies")) {
				movies = ParseMovies(*text);
			}
			if (g_starting) {
				s.iconSortingTags = iconSortingTags;
				s.SetMovies(patch, std::move(movies));
			} else if ((iconSortingTags != s.iconSortingTags || patch != s.patchStarUIParser || movies != s.patchedMovies) && !g_restartLogged) {
				g_restartLogged = true;
				REX::INFO("OSF Settings: IconSortingTags' icons, the parser patch and the patched movies change the next time the game starts");
			}

			REX::INFO("Settings from OSF Settings: probe log {} (up to {}), debug log {}, name icons {} (up to {}, {} px apart), color picker {} "
					  "(key {:#04x}, {} colors), StarUI HUD's loot list {}, its item under the crosshair {}, own sidebar groups for icons of their own in {}{}",
				s.probeLog, s.probeLimit, s.debugLog, s.nameIcons, s.maxNameIcons, s.nameIconSpacing, s.colorPicker, s.colorPickerKey,
				s.colorPalette.size(), s.hudLootList, s.hudCrosshair, ownGroups.empty() ? "no category" : ownGroups,
				g_starting ? std::format(", IconSortingTags' icons {}, parser patch {} ({} movies)", s.iconSortingTags, s.patchStarUIParser,
								 s.patchedMovies.size()) :
							 std::string());
		}

		// Runs on an SFSE task, without a main-thread guarantee: only flag the change here.
		void OnChanged(const char*, const char*, void*) noexcept
		{
			g_dirty.store(true);
		}
	}

	void Connect()
	{
		if (!g_settings.Init()) {
			REX::INFO("OSF Settings not found; using the INI");
			return;
		}
		// Subscribe before the first read, so no change falls in between.
		OSFSettings::API::Subscription subscription{};
		if (const auto status = g_settings.Subscribe(kModID, OnChanged, nullptr, &subscription); status != Status::Ok) {
			REX::WARN("OSF Settings: could not subscribe to changes (status {}); values are read once", std::to_underlying(status));
		}
		g_connected = true;
		if (g_settings.IsReady()) {
			Read();
		} else {
			REX::INFO("OSF Settings found but not ready yet; reading its values when it is");
		}
	}

	void ApplyChanges()
	{
		if (g_connected && g_dirty.exchange(false)) {
			Read();
		}
	}

	void StartupDone()
	{
		g_starting = false;
	}
}
