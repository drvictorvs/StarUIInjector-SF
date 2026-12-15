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

		struct Pattern
		{
			std::string glob;  // lower case
			std::string tag;
			std::string source;
		};

		struct ColorRule
		{
			std::string                glob;  // lower case
			std::uint32_t              color{};
			std::vector<RE::FormType>  types;  // empty: any
			bool                       byName{ false };
			std::string                source;
		};

		std::vector<Tag>                                 g_tags;
		std::vector<Pattern>                             g_patterns;      // [EditorIDs]
		std::vector<Pattern>                             g_namePatterns;  // [Names]
		std::vector<ColorRule>                           g_colors;        // [Colors], then [NameColors]
		std::unordered_map<std::uint32_t, const std::string*> g_matched;  // FormID -> pattern tag (nullptr: none)
		std::unordered_map<std::uint32_t, std::optional<std::uint32_t>> g_colored;  // FormID -> color (nullopt: none)
		std::vector<std::string>                         g_iconLibraries;
		std::mutex                                       g_matchLock;  // TagFor runs from the menu tick and from StarUI's list hook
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

		// StarUI's own icons are written Tags.X, Cats.X, Icon.X or Rarity.X (or a bare class name).
		std::string FullClass(const std::string& a_class)
		{
			const auto dot = a_class.find('.');
			if (dot == std::string::npos) {
				return "M8r.Starfield.Gfx." + a_class;
			}
			const auto first = a_class.substr(0, dot);
			if (first == "Tags" || first == "Cats" || first == "Icon" || first == "Rarity") {
				return "M8r.Starfield.Gfx." + a_class;
			}
			return a_class;
		}

		// Case-insensitive glob: * any run of characters, ? any one. a_glob is lower case.
		bool GlobMatch(std::string_view a_glob, std::string_view a_text)
		{
			std::size_t g = 0, t = 0, star = std::string_view::npos, mark = 0;
			while (t < a_text.size()) {
				const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(a_text[t])));
				if (g < a_glob.size() && (a_glob[g] == '?' || a_glob[g] == c)) {
					++g;
					++t;
				} else if (g < a_glob.size() && a_glob[g] == '*') {
					star = g++;
					mark = t;
				} else if (star != std::string_view::npos) {
					g = star + 1;
					t = ++mark;
				} else {
					return false;
				}
			}
			while (g < a_glob.size() && a_glob[g] == '*') {
				++g;
			}
			return g == a_glob.size();
		}

		std::optional<std::uint32_t> ParseColor(std::string a_text)
		{
			a_text = Trim(a_text);
			if (!a_text.empty() && a_text.front() == '#') {
				a_text.erase(0, 1);
			} else if (a_text.size() > 2 && a_text[0] == '0' && (a_text[1] == 'x' || a_text[1] == 'X')) {
				a_text.erase(0, 2);
			}
			if (a_text.size() != 6) {
				return std::nullopt;
			}
			const auto value = ParseHex(a_text);
			return value ? std::optional(*value & 0xFFFFFF) : std::nullopt;
		}

		// "pattern = RRGGBB[, TYPE TYPE ...]" in [Colors] or [NameColors].
		void AddColor(const std::string& a_key, const std::string& a_value, bool a_byName, const std::string& a_source)
		{
			const auto parts = Split(a_value, ',');
			const auto color = ParseColor(parts[0]);
			if (a_key.empty() || !color) {
				REX::WARN("{}: \"{} = {}\" is not pattern = RRGGBB", a_source, a_key, a_value);
				return;
			}
			ColorRule rule{ Lower(a_key), *color, {}, a_byName, a_source };
			if (parts.size() > 1) {
				std::string word;
				std::istringstream words(parts[1]);
				while (words >> word) {
					const auto type = RE::StringToFormType(word);
					if (type == RE::FormType::kNONE) {
						REX::WARN("{}: \"{}\": {} is not a record type (such as ARMO or WEAP)", a_source, a_key, word);
						continue;
					}
					rule.types.push_back(type);
				}
			}
			REX::INFO("{}: {} matching \"{}\"{}{} -> color {:06X}", a_source, a_byName ? "Names" : "EditorIDs", a_key,
				rule.types.empty() ? "" : ", ", rule.types.empty() ? "" : parts[1], rule.color);
			g_colors.push_back(std::move(rule));
		}

		void AddTag(const std::string& a_name, const std::string& a_value, const std::string& a_source)
		{
			const auto parts = Split(a_value, ',');
			Tag tag;
			tag.name = a_name;
			tag.source = a_source;
			for (const auto& cls : Split(parts[0], '|')) {
				if (!cls.empty()) {
					tag.iconClasses.push_back(FullClass(cls));
				}
			}
			if (tag.iconClasses.empty()) {
				REX::WARN("{}: tag \"{}\" has no icon class", a_source, a_name);
				return;
			}
			if (parts.size() > 1 && !parts[1].empty()) {
				if (const auto value = ParseColor(parts[1]); value) {
					tag.color = *value;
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
		g_patterns.clear();
		g_namePatterns.clear();
		g_colors.clear();
		g_matched.clear();
		g_colored.clear();
		g_iconLibraries.clear();
		g_plugins.clear();
		g_full.clear();
		g_medium.clear();
		g_small.clear();
		ReadLoadOrder();

		std::error_code ec;
		const auto      iconFolder = std::filesystem::path("Data/Interface/StarUIInjector");
		if (std::filesystem::is_directory(iconFolder, ec)) {
			for (const auto& entry : std::filesystem::directory_iterator(iconFolder, ec)) {
				if (entry.is_regular_file() && Lower(entry.path().extension().string()) == ".swf") {
					g_iconLibraries.push_back(entry.path().filename().string());
				}
			}
			std::ranges::sort(g_iconLibraries, [](const auto& a, const auto& b) { return Lower(a) < Lower(b); });
		}
		for (const auto& library : g_iconLibraries) {
			REX::INFO("Icon library: {}/{}", iconFolder.string(), library);
		}

		const auto folder = std::filesystem::path("Data/SFSE/Plugins/StarUIInjector");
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
			} else if (line.section == "editorids" || line.section == "names") {
				const bool byName = line.section == "names";
				if (line.key.empty() || line.value.empty()) {
					REX::WARN("{}: \"{} = {}\" is not {} pattern = tag", line.source, line.key, line.value, byName ? "name" : "EditorID");
					continue;
				}
				(byName ? g_namePatterns : g_patterns).push_back({ Lower(line.key), line.value, line.source });
				REX::INFO("{}: {} matching \"{}\" -> \"{}\"", line.source, byName ? "Names" : "EditorIDs", line.key, line.value);
			} else if (line.section != "tags" && line.section != "colors" && line.section != "namecolors") {
				REX::WARN("{}: \"{}\" is outside [Tags], [Items], [EditorIDs], [Names], [Colors] and [NameColors]", line.source, line.key);
			}
		}
		// [Colors] before [NameColors], each in the files' order.
		for (const auto& line : lines) {
			if (line.section == "colors") {
				AddColor(line.key, line.value, false, line.source);
			}
		}
		for (const auto& line : lines) {
			if (line.section == "namecolors") {
				AddColor(line.key, line.value, true, line.source);
			}
		}
		REX::INFO("Rules: {} files, {} tags, {} items, {} EditorID and {} name patterns, {} color rules", files.size(), g_tags.size(),
			g_items.size(), g_patterns.size(), g_namePatterns.size(), g_colors.size());
	}

	const std::string* TagFor(std::uint32_t a_formID)
	{
		if (const auto it = g_items.find(a_formID); it != g_items.end()) {
			return &it->second;
		}
		if (g_patterns.empty() && g_namePatterns.empty()) {
			return nullptr;
		}
		const std::scoped_lock lock(g_matchLock);
		if (const auto it = g_matched.find(a_formID); it != g_matched.end()) {
			return it->second;
		}
		const std::string* tag = nullptr;
		const auto         match = [&](const std::vector<Pattern>& a_patterns, const std::string& a_text, const char* a_what) {
            if (a_text.empty()) {
                return;
            }
            for (const auto& pattern : a_patterns) {
                if (GlobMatch(pattern.glob, a_text)) {
                    tag = &pattern.tag;
                    if (Settings::Get().debugLog) {
                        REX::INFO("{:08X} ({}, {} \"{}\") matches \"{}\" ({}) -> \"{}\"", a_formID, Describe(a_formID), a_what, a_text,
                            pattern.glob, pattern.source, pattern.tag);
                    }
                    return;
                }
            }
		};
		match(g_patterns, EditorID(a_formID), "EditorID");
		if (!tag && !g_namePatterns.empty()) {
			match(g_namePatterns, Name(a_formID), "name");
		}
		g_matched.emplace(a_formID, tag);
		return tag;
	}

	std::optional<std::uint32_t> ColorFor(std::uint32_t a_formID)
	{
		if (g_colors.empty()) {
			return std::nullopt;
		}
		const std::scoped_lock lock(g_matchLock);
		if (const auto it = g_colored.find(a_formID); it != g_colored.end()) {
			return it->second;
		}
		std::optional<std::uint32_t> color;
		const auto*                  form = RE::TESForm::LookupByID(a_formID);
		if (form) {
			const auto  type = form->GetFormType();
			std::string editorID, name;
			bool        haveEditorID = false, haveName = false;
			for (const auto& rule : g_colors) {
				if (!rule.types.empty() && std::ranges::find(rule.types, type) == rule.types.end()) {
					continue;
				}
				if (rule.byName && !haveName) {
					name = Name(a_formID);
					haveName = true;
				} else if (!rule.byName && !haveEditorID) {
					editorID = EditorID(a_formID);
					haveEditorID = true;
				}
				const auto& text = rule.byName ? name : editorID;
				if (!text.empty() && GlobMatch(rule.glob, text)) {
					color = rule.color;
					if (Settings::Get().debugLog) {
						REX::INFO("{:08X} ({}, {} \"{}\") matches \"{}\" ({}) -> color {:06X}", a_formID, Describe(a_formID),
							rule.byName ? "name" : "EditorID", text, rule.glob, rule.source, rule.color);
					}
					break;
				}
			}
		}
		g_colored.emplace(a_formID, color);
		return color;
	}

	std::string Name(std::uint32_t a_formID)
	{
		auto* form = RE::TESForm::LookupByID(a_formID);
		auto* full = form ? starfield_cast<RE::TESFullName*>(form) : nullptr;
		const char* name = full ? full->GetFullName() : nullptr;
		return name ? name : "";
	}

	std::size_t ColorCount() { return g_colors.size(); }

	std::string EditorID(std::uint32_t a_formID)
	{
		const auto* form = RE::TESForm::LookupByID(a_formID);
		const char* editorID = form ? form->GetFormEditorID() : nullptr;
		return editorID ? editorID : "";
	}

	const std::vector<std::string>& IconLibraries() { return g_iconLibraries; }

	std::size_t PatternCount() { return g_patterns.size() + g_namePatterns.size(); }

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
