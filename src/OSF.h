#pragma once

// Optional OSF Settings integration (https://github.com/ozooma10/osf-settings-slim).
//
// With OSFSettings.dll loaded, the page from Data/SFSE/Plugins/OSF/Settings/schemas/staruiinjector-sf.json
// supplies the settings (the INI is then only what the plugin starts with), and changes apply while the
// game runs. Three of them shape what the plugin sets up while the game starts (bIconSortingTags,
// bPatchStarUIParser, sPatchedMovies): a change to those applies the next time the game starts.
// Without OSF Settings, the INI is used.
namespace SUII::OSF
{
	inline constexpr const char* kModID = "staruiinjector-sf";

	// At SFSE kPostLoad: attaches to OSF Settings if it's loaded, subscribes to changes and reads the
	// values if it's ready.
	void Connect();

	// Applies values changed in OSF Settings since last time. Called once a frame from the menu update,
	// and once before the plugin sets itself up (kPostDataLoad).
	void ApplyChanges();

	// After the plugin has set itself up: from now on the start-up settings wait for the next start.
	void StartupDone();
}
