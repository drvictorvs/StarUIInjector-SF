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
			if (key == "benabled") {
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
			} else if (key == "bpatchstaruiparser") {
				patchStarUIParser = ParseBool(value, patchStarUIParser);
			} else if (key == "spatchedmovies") {
				patchedMovies.clear();
				for (std::size_t start = 0; start <= value.size();) {
					const auto comma = std::min(value.find(',', start), value.size());
					if (auto name = Lower(Trim(std::string_view(value).substr(start, comma - start))); !name.empty()) {
						patchedMovies.push_back(std::move(name));
					}
					start = comma + 1;
				}
			}
		}
	}
}
