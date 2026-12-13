#include "Rules.h"

#include "Settings.h"

namespace SUII::Rules
{
	namespace
	{
		enum class Tier
		{
			kFull,
			kMedium,
			kSmall
		};

		struct Plugin
		{
			std::string   name;
			Tier          tier{ Tier::kFull };
			std::uint32_t index{ 0 };
		};

		std::vector<Tag>                                 g_tags;
		std::unordered_map<std::uint32_t, std::string>   g_items;    // runtime FormID -> tag
		std::unordered_map<std::string, Plugin>          g_plugins;  // lower-case file name -> place in the load order
		std::unordered_map<std::uint32_t, std::string>   g_full, g_medium, g_small;

		void ReadLoadOrder()
		{
			auto* data = RE::TESDataHandler::GetSingleton();
			if (!data) {
				REX::ERROR("No TESDataHandler: items can't be matched to plugins");
				return;
			}
			auto& files = data->compiledFileCollection;
			std::uint32_t position = 0;
			for (auto* file : files.files) {
				if (file) {
					const std::string name = file->fileName;
					const std::uint32_t index = file->fileIndex.fullIndex;
					if (index != position) {
						REX::WARN("{}: full index {:02X}, but it is file {} in the list", name, index, position);
					}
					g_plugins[Lower(name)] = { name, Tier::kFull, index };
					g_full[index] = name;
				}
				++position;
			}
			for (auto* file : files.mediumFiles) {
				if (file) {
					const std::string name = file->fileName;
					const std::uint32_t index = file->fileIndex.mediumIndex;
					g_plugins[Lower(name)] = { name, Tier::kMedium, index };
					g_medium[index] = name;
				}
			}
			for (auto* file : files.smallFiles) {
				if (file) {
					const std::string name = file->fileName;
					const std::uint32_t index = file->fileIndex.smallIndex;
					g_plugins[Lower(name)] = { name, Tier::kSmall, index };
					g_small[index] = name;
				}
			}
			REX::INFO("Load order: {} full, {} medium and {} small plugins", g_full.size(), g_medium.size(), g_small.size());
		}

		std::uint32_t RuntimeID(const Plugin& a_plugin, std::uint32_t a_local)
		{
			switch (a_plugin.tier) {
			case Tier::kSmall:
				return 0xFE000000u | ((a_plugin.index & 0xFFF) << 12) | (a_local & 0xFFF);
			case Tier::kMedium:
				return 0xFD000000u | ((a_plugin.index & 0xFF) << 16) | (a_local & 0xFFFF);
			default:
				return ((a_plugin.index & 0xFF) << 24) | (a_local & 0xFFFFFF);
			}
		}

		std::optional<std::uint32_t> ParseHex(std::string_view a_text)
		{
			auto text = Trim(a_text);
			if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
				text.erase(0, 2);
			}
			if (text.empty() || text.size() > 8) {
				return std::nullopt;
			}
			std::uint32_t value = 0;
			for (const char c : text) {
				value <<= 4;
				if (c >= '0' && c <= '9') {
					value |= static_cast<std::uint32_t>(c - '0');
				} else if (c >= 'a' && c <= 'f') {
					value |= static_cast<std::uint32_t>(c - 'a' + 10);
				} else if (c >= 'A' && c <= 'F') {
					value |= static_cast<std::uint32_t>(c - 'A' + 10);
				} else {
					return std::nullopt;
				}
			}
			return value;
		}

		std::vector<std::string> Split(std::string_view a_text, char a_sep)
		{
			std::vector<std::string> out;
			std::size_t              start = 0;
			while (true) {
				const auto at = a_text.find(a_sep, start);
				out.push_back(Trim(a_text.substr(start, at == std::string_view::npos ? std::string_view::npos : at - start)));
				if (at == std::string_view::npos) {
					return out;
				}
				start = at + 1;
			}
		}

		void AddTag(const std::string& a_name, const std::string& a_value, const std::string& a_source)
		{
			const auto parts = Split(a_value, ',');
			Tag tag;
			tag.name = a_name;
			tag.source = a_source;
			tag.iconClass = parts[0];
			if (tag.iconClass.empty()) {
				REX::WARN("{}: tag \"{}\" has no icon class", a_source, a_name);
				return;
			}
			if (!tag.iconClass.starts_with("M8r.")) {
				tag.iconClass = "M8r.Starfield.Gfx." + tag.iconClass;
			}
			if (parts.size() > 1 && !parts[1].empty()) {
				auto color = parts[1];
				if (!color.empty() && color.front() == '#') {
					color.erase(0, 1);
				}
				if (const auto value = ParseHex(color); value) {
					tag.color = *value & 0xFFFFFF;
				} else {
					REX::WARN("{}: tag \"{}\": \"{}\" is not a color (RRGGBB)", a_source, a_name, parts[1]);
				}
			}
			if (parts.size() > 2 && !parts[2].empty()) {
				try {
					tag.sort = std::stoi(parts[2]);
				} catch (...) {
					REX::WARN("{}: tag \"{}\": \"{}\" is not a number", a_source, a_name, parts[2]);
				}
			}
			for (auto& existing : g_tags) {
				if (existing.name == tag.name) {
					REX::INFO("{}: tag \"{}\" replaces the one from {}", a_source, a_name, existing.source);
					existing = tag;
					return;
				}
			}
			g_tags.push_back(tag);
		}

		void AddItem(const std::string& a_key, const std::string& a_tag, const std::string& a_source,
			std::unordered_set<std::string>& a_missingPlugins)
		{
			const auto bar = a_key.rfind('|');
			if (bar == std::string::npos || a_tag.empty()) {
				REX::WARN("{}: \"{} = {}\" is not Plugin.esm|FormID = tag", a_source, a_key, a_tag);
				return;
			}
			const auto pluginName = Trim(std::string_view(a_key).substr(0, bar));
			const auto local = ParseHex(std::string_view(a_key).substr(bar + 1));
			if (!local) {
				REX::WARN("{}: \"{}\" has no hex FormID after the |", a_source, a_key);
				return;
			}
			const auto it = g_plugins.find(Lower(pluginName));
			if (it == g_plugins.end()) {
				if (a_missingPlugins.insert(Lower(pluginName)).second) {
					REX::INFO("{}: {} isn't loaded; its items are skipped", a_source, pluginName);
				}
				return;
			}
			const auto id = RuntimeID(it->second, *local);
			const auto* form = RE::TESForm::LookupByID(id);
			if (!form) {
				REX::WARN("{}: {}|{:X} is {:08X} in this load order, but there is no such form", a_source, it->second.name, *local, id);
				return;
			}
			const char* editorID = form->GetFormEditorID();
			g_items[id] = a_tag;
			REX::INFO("{}: {}|{:X} = {:08X} (form type {}{}{}) -> \"{}\"", a_source, it->second.name, *local, id,
				static_cast<std::uint32_t>(form->GetFormType()), editorID && *editorID ? ", " : "", editorID ? editorID : "", a_tag);
		}
	}

	void Load()
	{
		g_tags.clear();
		g_items.clear();
		g_plugins.clear();
		g_full.clear();
		g_medium.clear();
		g_small.clear();
		ReadLoadOrder();

		const auto      folder = std::filesystem::path("Data/SFSE/Plugins/StarUIInjector");
		std::error_code ec;
		if (!std::filesystem::is_directory(folder, ec)) {
			REX::INFO("No {} folder: no rules", folder.string());
			return;
		}
		std::vector<std::filesystem::path> files;
		for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
			if (entry.is_regular_file() && Lower(entry.path().extension().string()) == ".ini") {
				files.push_back(entry.path());
			}
		}
		std::ranges::sort(files, [](const auto& a, const auto& b) { return Lower(a.filename().string()) < Lower(b.filename().string()); });

		// Two passes: every [Tags] first, so an item may use a tag from any file.
		struct Line
		{
			std::string section, key, value, source;
		};
		std::vector<Line> lines;
		for (const auto& path : files) {
			std::ifstream file(path);
			if (!file) {
				REX::WARN("Could not read {}", path.string());
				continue;
			}
			const auto  source = path.filename().string();
			std::string section;
			std::string line;
			while (std::getline(file, line)) {
				// Only ; starts a comment here, so a color may be written #RRGGBB.
				if (const auto comment = line.find(';'); comment != std::string::npos) {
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
				if (eq == std::string::npos) {
					REX::WARN("{}: \"{}\" has no =", source, line);
					continue;
				}
				lines.push_back({ section, Trim(std::string_view(line).substr(0, eq)), Trim(std::string_view(line).substr(eq + 1)), source });
			}
		}
		for (const auto& line : lines) {
			if (line.section == "tags") {
				AddTag(line.key, line.value, line.source);
			}
		}
		std::unordered_set<std::string> missingPlugins;
		for (const auto& line : lines) {
			if (line.section == "items") {
				AddItem(line.key, line.value, line.source, missingPlugins);
			} else if (line.section != "tags") {
				REX::WARN("{}: \"{}\" is outside [Tags] and [Items]", line.source, line.key);
			}
		}
		REX::INFO("Rules: {} files, {} tags, {} items", files.size(), g_tags.size(), g_items.size());
	}

	const std::string* TagFor(std::uint32_t a_formID)
	{
		const auto it = g_items.find(a_formID);
		return it != g_items.end() ? &it->second : nullptr;
	}

	const std::vector<Tag>& Tags() { return g_tags; }

	std::size_t ItemCount() { return g_items.size(); }

	std::string Describe(std::uint32_t a_formID)
	{
		const auto top = a_formID >> 24;
		const std::unordered_map<std::uint32_t, std::string>* table = &g_full;
		std::uint32_t index = top;
		std::uint32_t local = a_formID & 0xFFFFFF;
		if (top == 0xFE) {
			table = &g_small;
			index = (a_formID >> 12) & 0xFFF;
			local = a_formID & 0xFFF;
		} else if (top == 0xFD) {
			table = &g_medium;
			index = (a_formID >> 16) & 0xFF;
			local = a_formID & 0xFFFF;
		}
		const auto it = table->find(index);
		return it != table->end() ? std::format("{}|{:X}", it->second, local) : std::string("?");
	}
}
