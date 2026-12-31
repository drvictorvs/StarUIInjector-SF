#pragma once

// Data/SFSE/Plugins/StarUIInjectorSF.ini
namespace SUII
{
	struct Settings
	{
		bool          hudIcons{ true };
		bool          enabled{ true };
		bool          probeLog{ true };   // log what StarUI shows for each item, the first time each menu opens
		std::uint32_t probeLimit{ 400 };  // at most this many items per menu in that log
		bool          debugLog{ true };  // log every retagged item and every list refresh

		static Settings& Get()
		{
			static Settings settings;
			return settings;
		}

		void Load();
	};

	std::string Trim(std::string_view a_text);
	std::string Lower(std::string_view a_text);
}
