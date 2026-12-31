#include "Settings.h"

namespace SUII
{
	std::string Trim(std::string_view a_text)
	{
		const auto first = a_text.find_first_not_of(" \t\r\n");
		if (first == std::string_view::npos) {
			return {};
		}
		const auto last = a_text.find_last_not_of(" \t\r\n");
		return std::string(a_text.substr(first, last - first + 1));
	}

	std::string Lower(std::string_view a_text)
	{
		std::string out(a_text);
		std::ranges::transform(out, out.begin(), [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
		return out;
	}

	std::vector<std::string> ParseMovies(std::string_view a_text)
	{
		std::vector<std::string> movies;
		for (std::size_t start = 0; start <= a_text.size();) {
			const auto comma = std::min(a_text.find(',', start), a_text.size());
			if (auto name = Lower(Trim(a_text.substr(start, comma - start))); !name.empty()) {
				movies.push_back(std::move(name));
			}
			start = comma + 1;
		}
		return movies;
	}

	std::optional<std::size_t> CategoryOf(std::uint32_t a_filterFlag)
	{
		// StarUI's parser: aid, then misc and resources, notes, throwables, weapons, then the rest.
		for (const auto flag : { 256u, 1024u, 4096u, 512u, 128u, 2u, 4u, 8u, 16u, 32u, 64u }) {
			if (a_filterFlag & flag) {
				const auto it = std::ranges::find(kCategories, flag, &Category::flag);
				return static_cast<std::size_t>(it - kCategories.begin());
			}
		}
		return std::nullopt;
	}

	std::optional<std::vector<std::uint32_t>> ParsePalette(std::string_view a_text, std::string_view a_what)
	{
		std::vector<std::uint32_t> colors;
		for (std::size_t start = 0; start <= a_text.size();) {
			const auto comma = std::min(a_text.find(',', start), a_text.size());
			auto       color = Trim(a_text.substr(start, comma - start));
			start = comma + 1;
			if (color.empty()) {
				continue;
			}
			if (color.front() == '#') {
				color.erase(0, 1);
			}
			std::uint32_t parsed = 0;
			const auto    end = color.data() + color.size();
			if (color.size() != 6 || std::from_chars(color.data(), end, parsed, 16).ptr != end) {
				REX::WARN("{}: \"{}\" is not a color (RRGGBB)", a_what, color);
				continue;
			}
			if (colors.size() < 24) {
				colors.push_back(parsed);
			}
		}
		if (colors.empty()) {
			REX::WARN("{} has no colors; keeping the palette as it was", a_what);
			return std::nullopt;
		}
		return colors;
	}

	bool Settings::PatchesMovie(std::string_view a_name) const
	{
		const std::scoped_lock lock(moviesLock);
		return patchStarUIParser && std::ranges::find(patchedMovies, a_name) != patchedMovies.end();
	}

	void Settings::SetMovies(bool a_patch, std::vector<std::string> a_movies)
	{
		const std::scoped_lock lock(moviesLock);
		patchStarUIParser = a_patch;
		patchedMovies = std::move(a_movies);
	}

	namespace
	{
		bool ParseBool(std::string_view a_value, bool a_default)
		{
			const auto v = Lower(Trim(a_value));
			if (v == "1" || v == "true" || v == "yes" || v == "on") {
				return true;
			}
			if (v == "0" || v == "false" || v == "no" || v == "off") {
				return false;
			}
			return a_default;
		}
	}

	void Settings::Load()
	{
		const auto    path = std::filesystem::path("Data/SFSE/Plugins/StarUIInjectorSF.ini");
		std::ifstream file(path);
		if (!file) {
			REX::INFO("No {} found; using defaults", path.string());
			return;
		}
		std::string section;
		std::string line;
		while (std::getline(file, line)) {
			if (const auto comment = line.find_first_of(";#"); comment != std::string::npos) {
				line.erase(comment);
			}
			line = Trim(line);
			if (line.empty()) {
				continue;
			}
			if (line.front() == '[' && line.back() == ']') {
				section = Lower(Trim(std::string_view(line).substr(1, line.size() - 2)));
				continue;
			}
			const auto eq = line.find('=');
			if (eq == std::string::npos || section != "general") {
				continue;
			}
			const auto key = Lower(Trim(std::string_view(line).substr(0, eq)));
			const auto value = Trim(std::string_view(line).substr(eq + 1));
			if (key == "bhudicons") {
				hudIcons = ParseBool(value, hudIcons);
			} else if (key == "bfavoritesicons") {
				favoritesIcons = ParseBool(value, favoritesIcons);
			} else if (key == "benabled") {
				enabled = ParseBool(value, enabled);
			} else if (key == "bprobelog") {
				probeLog = ParseBool(value, probeLog);
			} else if (key == "iprobelimit") {
				try {
					probeLimit = static_cast<std::uint32_t>(std::stoul(value));
				} catch (...) {
					REX::WARN("iProbeLimit: \"{}\" is not a number", value);
				}
			} else if (key == "bdebuglog") {
				debugLog = ParseBool(value, debugLog);
			} else if (key == "bnameicons") {
				nameIcons = ParseBool(value, nameIcons);
			} else if (key == "biconsortingtags") {
				iconSortingTags = ParseBool(value, iconSortingTags);
			} else if (key == "imaxnameicons") {
				try {
					maxNameIcons = static_cast<std::uint32_t>(std::stoul(value));
				} catch (...) {
					REX::WARN("iMaxNameIcons: \"{}\" is not a number", value);
				}
			} else if (key == "inameiconspacing") {
				try {
					nameIconSpacing = static_cast<std::uint32_t>(std::stoul(value));
				} catch (...) {
					REX::WARN("iNameIconSpacing: \"{}\" is not a number", value);
				}
			} else if (key == "bcolorpicker") {
				colorPicker = ParseBool(value, colorPicker);
			} else if (key == "icolorpickerkey") {
				try {
					const auto code = std::stoul(value, nullptr, 0);  // 114 or 0x72
					if (code > 0 && code < 0xFF) {
						colorPickerKey = static_cast<std::uint32_t>(code);
					} else {
						REX::WARN("iColorPickerKey: {} is not a key code (1 to 254)", value);
					}
				} catch (...) {
					REX::WARN("iColorPickerKey: \"{}\" is not a number", value);
				}
			} else if (key == "scolorpalette") {
				if (auto colors = ParsePalette(value, "sColorPalette")) {
					colorPalette = std::move(*colors);
				}
			} else if (key == "bhudlootlist") {
				hudLootList = ParseBool(value, hudLootList);
			} else if (key == "bhudcrosshair") {
				hudCrosshair = ParseBool(value, hudCrosshair);
			} else if (key.starts_with("bkeepgroups")) {
				const auto it = std::ranges::find_if(kCategories, [&](const Category& a_c) { return "bkeepgroups" + Lower(a_c.name) == key; });
				if (it != kCategories.end()) {
					keepGroups[static_cast<std::size_t>(it - kCategories.begin())] = ParseBool(value, true);
				} else {
					REX::WARN("{}: no such category", key);
				}
			} else if (key == "bpatchstaruiparser") {
				patchStarUIParser = ParseBool(value, patchStarUIParser);
			} else if (key == "spatchedmovies") {
				patchedMovies = ParseMovies(value);
			}
		}
	}
}
