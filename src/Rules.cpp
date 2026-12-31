#include "Rules.h"

#include "IstIcons.h"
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

		struct HudPattern
		{
			std::string type, glob, icon;
		};
		std::vector<HudPattern> g_hudPatterns;
		std::unordered_map<std::uint32_t, std::string> g_hudItems;

		// A pattern rule: [EditorIDs] and [Names] give a tag, [Colors] and [NameColors] a color.
		struct Pattern
		{
			std::string               glob;  // lower case
			bool                      byName{ false };
			std::vector<RE::FormType> types;  // empty: any
			std::string               tag;
			std::uint32_t             color{};
			std::string               source;
		};

		std::vector<Tag>                                 g_tags;
		std::vector<Pattern>                             g_patterns;  // tags, in file and line order
		std::vector<Pattern>                             g_colors;    // colors, in file and line order

		bool GlobMatch(std::string_view a_glob, std::string_view a_text);

		// A condition of a [Variants] or [NameIcons] rule.
		struct Condition
		{
			enum class Kind
			{
				kQuest,     // quest
				kDamage,    // damage:physical|energy|particle|em
				kEffect,    // effect:<magic effect EditorID pattern>
				kKeyword,   // keyword:<keyword EditorID pattern>
				kEditorID,  // editorid:<pattern>
				kName,      // name:<pattern>
				kTag,       // tag:<pattern>
				kType,      // type:<record types>
			};
			Kind                      kind{ Kind::kQuest };
			bool                      negate{ false };
			std::vector<std::string>  globs;  // lower case; any of them ("a|b")
			std::vector<RE::FormType> types;

			bool Matches(std::string_view a_text) const
			{
				return std::ranges::any_of(globs, [&](const std::string& a_glob) { return GlobMatch(a_glob, a_text); });
			}
		};

		struct VariantRule
		{
			std::vector<std::string> tagGlobs;  // lower case; any of them
			std::vector<Condition> conditions;
			Variant                variant;
		};

		struct NameIconRule
		{
			std::vector<Condition>       conditions;
			std::string                  character;  // UTF-8
			std::optional<std::uint32_t> color;
			std::string                  text;
			std::string                  source;
		};

		std::vector<VariantRule>  g_variantRules;
		std::unordered_map<std::uint32_t, Variant> g_itemIcons;  // [ItemIcons]: runtime FormID -> its icon
		// Variants made of a "next" line's icon and the color of the line after it the item meets, by
		// the two lines' ids; made once each, kept for the session (entries keep pointers to them).
		std::map<std::pair<std::string, std::string>, Variant> g_composed;
		std::mutex                                             g_composedLock;
		std::vector<NameIconRule> g_nameIconRules;
		bool                      g_wantsQuest{ false };
		std::size_t               g_istSkipped{ 0 };  // rules left out: only IconSortingTags' icons, with bIconSortingTags = 0
		// [DamageColors]: family -> color (nullopt: the tag's own color)
		std::unordered_map<std::string, std::optional<std::uint32_t>> g_damageColors;

		// What the conditions read about a base form, worked out once per form.
		struct Facts
		{
			RE::FormType             type{ RE::FormType::kNONE };
			std::string              editorID;  // lower case
			std::string              name;      // lower case
			std::vector<std::string> keywords;  // keyword EditorIDs, lower case
			std::vector<std::string> effects;   // magic effect EditorIDs, lower case (aid items)
		};
		std::unordered_map<std::uint32_t, Facts> g_facts;
		std::mutex                               g_factsLock;
		std::unordered_map<std::uint32_t, const std::string*> g_matched;  // FormID -> pattern tag (nullptr: none)
		std::unordered_map<std::uint32_t, std::optional<std::uint32_t>> g_colored;  // FormID -> color (nullopt: none)
		std::vector<std::string>                         g_iconLibraries;
		std::mutex                                       g_matchLock;  // TagFor runs from the menu tick and from StarUI's list hook
		std::unordered_map<std::uint32_t, std::string>   g_items;    // runtime FormID -> tag
		std::unordered_map<std::string, Plugin>          g_plugins;  // lower-case file name -> place in the load order
		std::unordered_map<std::uint32_t, std::string>   g_full, g_medium, g_small;

		// [ItemColors]. The user's file (the color picker's) is kept line by line, items of plugins that
		// aren't loaded included, so the plugin can write it back whole.
		constexpr auto kUserFile = "UserColors.ini";

		struct UserLine
		{
			std::string   plugin;  // as written, or as the load order spells it
			std::uint32_t local{ 0 };
			std::uint32_t color{ 0 };
			std::string   note;  // the item's name, after the ;
		};

		std::vector<UserLine>                            g_userFile;
		std::unordered_map<std::uint32_t, std::uint32_t> g_userColors;  // FormID -> the user's color
		std::unordered_map<std::uint32_t, std::uint32_t> g_itemColors;  // FormID -> the other files' [ItemColors]
		std::mutex                                       g_userLock;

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

		// "a|b|c" -> the lower-case alternatives, blank ones left out.
		std::vector<std::string> Alternatives(std::string_view a_text)
		{
			std::vector<std::string> out;
			for (auto& part : Split(a_text, '|')) {
				if (!part.empty()) {
					out.push_back(Lower(part));
				}
			}
			return out;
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

		// "class | fallback | ..." -> full class names. IconSortingTags' icons (StarUIInjector.IST_XXXX)
		// are left out when bIconSortingTags is off, so the next class stands in.
		std::vector<std::string> IconClasses(std::string_view a_text)
		{
			std::vector<std::string> out;
			for (const auto& cls : Split(a_text, '|')) {
				if (cls.empty() || (!Settings::Get().iconSortingTags && cls.starts_with("StarUIInjector.IST_"))) {
					continue;
				}
				out.push_back(FullClass(cls));
			}
			return out;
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

		// "pattern = tag[, TYPE TYPE ...]" in [EditorIDs] or [Names], "pattern = RRGGBB[, TYPE ...]" in
		// [Colors] or [NameColors].
		void AddPattern(const std::string& a_key, const std::string& a_value, bool a_byName, bool a_color, const std::string& a_source)
		{
			const auto parts = Split(a_value, ',');
			Pattern    rule{ Lower(a_key), a_byName, {}, {}, 0, a_source };
			const char* what = a_byName ? "name" : "EditorID";
			if (a_color) {
				const auto color = ParseColor(parts[0]);
				if (a_key.empty() || !color) {
					REX::WARN("{}: \"{} = {}\" is not {} pattern = RRGGBB", a_source, a_key, a_value, what);
					return;
				}
				rule.color = *color;
			} else {
				if (a_key.empty() || parts[0].empty()) {
					REX::WARN("{}: \"{} = {}\" is not {} pattern = tag", a_source, a_key, a_value, what);
					return;
				}
				rule.tag = parts[0];
			}
			if (parts.size() > 1) {
				std::string        word;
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
			const std::string types = rule.types.empty() ? std::string() : " (" + parts[1] + ")";
			if (a_color) {
				REX::INFO("{}: {}s matching \"{}\"{} -> color {:06X}", a_source, what, a_key, types, rule.color);
				g_colors.push_back(std::move(rule));
			} else {
				REX::INFO("{}: {}s matching \"{}\"{} -> \"{}\"", a_source, what, a_key, types, rule.tag);
				g_patterns.push_back(std::move(rule));
			}
		}

		// The first rule a form matches; its EditorID and name are looked up only if a rule needs them.
		const Pattern* FirstMatch(const std::vector<Pattern>& a_rules, std::uint32_t a_formID, std::string* a_matched)
		{
			const auto* form = RE::TESForm::LookupByID(a_formID);
			if (!form) {
				return nullptr;
			}
			const auto  type = form->GetFormType();
			std::string editorID, name;
			bool        haveEditorID = false, haveName = false;
			for (const auto& rule : a_rules) {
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
					*a_matched = text;
					return &rule;
				}
			}
			return nullptr;
		}

		std::string Utf8(std::uint32_t a_code)
		{
			std::string out;
			if (a_code < 0x80) {
				out += static_cast<char>(a_code);
			} else if (a_code < 0x800) {
				out += static_cast<char>(0xC0 | (a_code >> 6));
				out += static_cast<char>(0x80 | (a_code & 0x3F));
			} else if (a_code < 0x10000) {
				out += static_cast<char>(0xE0 | (a_code >> 12));
				out += static_cast<char>(0x80 | ((a_code >> 6) & 0x3F));
				out += static_cast<char>(0x80 | (a_code & 0x3F));
			} else {
				out += static_cast<char>(0xF0 | (a_code >> 18));
				out += static_cast<char>(0x80 | ((a_code >> 12) & 0x3F));
				out += static_cast<char>(0x80 | ((a_code >> 6) & 0x3F));
				out += static_cast<char>(0x80 | (a_code & 0x3F));
			}
			return out;
		}

		// "a & !b & c" -> conditions; false (and a warning) if one can't be read.
		bool ParseConditions(std::string_view a_text, std::vector<Condition>* a_out, const std::string& a_source)
		{
			using Kind = Condition::Kind;
			for (auto part : Split(a_text, '&')) {
				Condition c;
				if (!part.empty() && part.front() == '!') {
					c.negate = true;
					part = Trim(std::string_view(part).substr(1));
				}
				const auto colon = part.find(':');
				const auto kind = Lower(colon == std::string::npos ? part : part.substr(0, colon));
				const auto arg = colon == std::string::npos ? std::string() : Trim(std::string_view(part).substr(colon + 1));
				if (kind == "quest" && colon == std::string::npos) {
					c.kind = Kind::kQuest;
					g_wantsQuest = true;
				} else if (kind == "damage") {
					c.kind = Kind::kDamage;
					c.globs = Alternatives(arg);
					for (const auto& family : c.globs) {
						if (family != "physical" && family != "energy" && family != "particle" && family != "em" && family != "electric") {
							REX::WARN("{}: \"{}\": damage is physical, energy, electric, particle or em", a_source, part);
							return false;
						}
					}
				} else if (kind == "effect" || kind == "keyword" || kind == "editorid" || kind == "name" || kind == "tag") {
					c.kind = kind == "effect" ? Kind::kEffect : kind == "keyword" ? Kind::kKeyword : kind == "editorid" ? Kind::kEditorID :
					         kind == "name"   ? Kind::kName :
					                            Kind::kTag;
					c.globs = Alternatives(arg);
					if (c.globs.empty()) {
						REX::WARN("{}: \"{}\" needs a pattern", a_source, part);
						return false;
					}
				} else if (kind == "type") {
					c.kind = Kind::kType;
					std::string        word;
					std::istringstream words(arg);
					while (words >> word) {
						const auto type = RE::StringToFormType(word);
						if (type == RE::FormType::kNONE) {
							REX::WARN("{}: \"{}\": {} is not a record type", a_source, part, word);
							return false;
						}
						c.types.push_back(type);
					}
				} else {
					REX::WARN("{}: \"{}\" is not a condition (quest, damage:, effect:, keyword:, editorid:, name:, tag:, type:)", a_source, part);
					return false;
				}
				a_out->push_back(std::move(c));
			}
			return true;
		}

		// "family = RRGGBB" in [DamageColors].
		void AddDamageColor(const std::string& a_key, const std::string& a_value, const std::string& a_source)
		{
			const auto family = Lower(a_key);
			if (family != "physical" && family != "energy" && family != "particle" && family != "em" && family != "electric") {
				REX::WARN("{}: [DamageColors] \"{}\": the families are physical, energy, electric, particle and em", a_source, a_key);
				return;
			}
			if (Trim(a_value).empty()) {
				g_damageColors[family] = std::nullopt;
				return;
			}
			const auto color = ParseColor(a_value);
			if (!color) {
				REX::WARN("{}: [DamageColors] \"{} = {}\" is not a color (RRGGBB)", a_source, a_key, a_value);
				return;
			}
			g_damageColors[family] = color;
		}

		// "class [| fallback ...], RRGGBB" (or "damage", or "next", for the color): a variant's icon and
		// color. False, with a warning, for one that changes nothing.
		bool ParseLook(const std::string& a_key, const std::string& a_value, const std::string& a_source, Variant& a_variant)
		{
			const auto parts = Split(a_value, ',');
			a_variant.iconClasses = IconClasses(parts[0]);
			if (parts.size() > 1 && Lower(parts[1]) == "damage") {
				a_variant.damageColor = true;
			} else if (parts.size() > 1 && Lower(parts[1]) == "next") {
				a_variant.colorNext = true;
				if (a_variant.iconClasses.empty()) {
					REX::WARN("{}: \"{} = {}\": next takes a color from the next line, but this line gives no icon", a_source, a_key, a_value);
					return false;
				}
			} else if (parts.size() > 1 && !parts[1].empty()) {
				a_variant.color = ParseColor(parts[1]);
				if (!a_variant.color) {
					REX::WARN("{}: \"{}\": {} is not a color (RRGGBB, or damage)", a_source, a_key, parts[1]);
				}
			}
			if (a_variant.iconClasses.empty() && !a_variant.color && !a_variant.damageColor) {
				if (!Settings::Get().iconSortingTags && parts[0].find("StarUIInjector.IST_") != std::string::npos) {
					++g_istSkipped;  // only IconSortingTags' icon, and those are off
				} else {
					REX::WARN("{}: \"{} = {}\" changes neither the icon nor the color", a_source, a_key, a_value);
				}
				return false;
			}
			return true;
		}

		// "tag + conditions = class [| fallback ...], RRGGBB" in [Variants] (or "damage" for the color).
		void AddVariant(const std::string& a_key, const std::string& a_value, const std::string& a_source)
		{
			const auto plus = a_key.find('+');
			VariantRule rule;
			for (const auto& glob : Split(std::string_view(a_key).substr(0, plus), '|')) {
				if (!glob.empty()) {
					rule.tagGlobs.push_back(Lower(glob));
				}
			}
			if (rule.tagGlobs.empty() ||
				(plus != std::string::npos && !ParseConditions(std::string_view(a_key).substr(plus + 1), &rule.conditions, a_source))) {
				REX::WARN("{}: \"{}\" is not tag + conditions", a_source, a_key);
				return;
			}
			if (!ParseLook(a_key, a_value, a_source, rule.variant)) {
				return;
			}
			// Rules with the same icon and color share an id, so their items share one tag (one entry in
			// StarUI's sidebar) for each tag they come from.
			const auto same = std::ranges::find_if(g_variantRules, [&](const VariantRule& a_other) {
				return a_other.variant.iconClasses == rule.variant.iconClasses && a_other.variant.color == rule.variant.color &&
				       a_other.variant.damageColor == rule.variant.damageColor && a_other.variant.colorNext == rule.variant.colorNext;
			});
			rule.variant.id = same != g_variantRules.end() ? same->variant.id : "v" + std::to_string(g_variantRules.size() + 1);
			rule.variant.text = a_key;
			rule.variant.source = a_source;
			REX::INFO("{}: variant {}: \"{}\" -> {}", a_source, rule.variant.id, a_key, a_value);
			g_variantRules.push_back(std::move(rule));
		}

		// "conditions = character, RRGGBB" in [NameIcons]; the character as U+XXXX or itself.
		void AddNameIcon(const std::string& a_key, const std::string& a_value, const std::string& a_source)
		{
			NameIconRule rule;
			if (!ParseConditions(a_key, &rule.conditions, a_source) || rule.conditions.empty()) {
				REX::WARN("{}: \"{}\" is not a list of conditions", a_source, a_key);
				return;
			}
			const auto parts = Split(a_value, ',');
			const auto& ch = parts[0];
			std::string        token;
			std::istringstream tokens(ch);
			while (tokens >> token) {  // U+XXXX, or the characters themselves
				if (token.size() > 2 && (token[0] == 'U' || token[0] == 'u') && token[1] == '+') {
					const auto code = ParseHex(token.substr(2));
					if (!code || *code == 0 || *code > 0x10FFFF) {
						REX::WARN("{}: \"{}\": {} is not a character", a_source, a_key, token);
						return;
					}
					rule.character += Utf8(*code);
				} else if (token.find_first_of("<>&\"'") == std::string::npos) {
					rule.character += token;
				} else {
					REX::WARN("{}: \"{}\": {} can't go in a name", a_source, a_key, token);
					return;
				}
			}
			if (rule.character.empty()) {
				REX::WARN("{}: \"{} = {}\": no character", a_source, a_key, a_value);
				return;
			}
			if (parts.size() > 1 && !parts[1].empty()) {
				rule.color = ParseColor(parts[1]);
			}
			rule.text = a_key;
			rule.source = a_source;
			REX::INFO("{}: name icon {} for \"{}\"", a_source, ch, a_key);
			g_nameIconRules.push_back(std::move(rule));
		}

		const Facts& FactsFor(std::uint32_t a_formID)
		{
			const std::scoped_lock lock(g_factsLock);
			if (const auto it = g_facts.find(a_formID); it != g_facts.end()) {
				return it->second;
			}
			Facts facts;
			if (auto* form = RE::TESForm::LookupByID(a_formID)) {
				facts.type = form->GetFormType();
				facts.editorID = Lower(EditorID(a_formID));
				facts.name = Lower(Name(a_formID));
				if (auto* keywords = starfield_cast<RE::BGSKeywordForm*>(form)) {
					for (auto* keyword : keywords->keywords) {
						if (keyword) {
							if (const char* id = keyword->GetFormEditorID(); id && *id) {
								facts.keywords.push_back(Lower(id));
							}
						}
					}
				}
				if (facts.type == RE::FormType::kALCH) {
					auto*       item = static_cast<RE::AlchemyItem*>(form);
					const auto& effects = item->listOfEffects;
					if (effects.size() <= 64) {  // a sanity check on the layout
						for (auto* effect : effects) {
							auto* setting = effect ? effect->effectSetting : nullptr;
							if (setting && setting->GetFormType() == RE::FormType::kMGEF) {
								if (const char* id = setting->GetFormEditorID(); id && *id) {
									facts.effects.push_back(Lower(id));
								}
							}
						}
					}
				}
			}
			return g_facts.emplace(a_formID, std::move(facts)).first->second;
		}

		bool Meets(const Condition& a_condition, const Entry& a_entry, const Facts& a_facts)
		{
			using Kind = Condition::Kind;
			const auto any = [&](const std::vector<std::string>& a_list) {
				return std::ranges::any_of(a_list, [&](const std::string& a_text) { return a_condition.Matches(a_text); });
			};
			bool result = false;
			switch (a_condition.kind) {
			case Kind::kQuest:
				result = a_entry.quest;
				break;
			case Kind::kDamage:
				{
					// damage:energy takes electric too (as before electric was a family of its own)
					const auto family = std::string(DamageFamily(a_entry.damage));
					result = !family.empty() && std::ranges::any_of(a_condition.globs, [&](const std::string& a_glob) {
						return a_glob == family || (a_glob == "energy" && family == "electric");
					});
					break;
				}
			case Kind::kEffect:
				result = any(a_facts.effects);
				break;
			case Kind::kKeyword:
				result = any(a_facts.keywords);
				break;
			case Kind::kEditorID:
				result = !a_facts.editorID.empty() && a_condition.Matches(a_facts.editorID);
				break;
			case Kind::kName:
				result = !a_facts.name.empty() && a_condition.Matches(a_facts.name);
				break;
			case Kind::kTag:
				result = a_condition.Matches(Lower(a_entry.tag));
				break;
			case Kind::kType:
				result = std::ranges::find(a_condition.types, a_facts.type) != a_condition.types.end();
				break;
			}
			return result != a_condition.negate;
		}

		bool MeetsAll(const std::vector<Condition>& a_conditions, const Entry& a_entry, const Facts& a_facts)
		{
			return std::ranges::all_of(a_conditions, [&](const Condition& a_c) { return Meets(a_c, a_entry, a_facts); });
		}

		void AddTag(const std::string& a_name, const std::string& a_value, const std::string& a_source)
		{
			const auto parts = Split(a_value, ',');
			Tag tag;
			tag.name = a_name;
			tag.source = a_source;
			tag.iconClasses = IconClasses(parts[0]);
			if (tag.iconClasses.empty() && !Settings::Get().iconSortingTags && parts[0].find("StarUIInjector.IST_") != std::string::npos) {
				++g_istSkipped;
				return;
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
			std::unordered_set<std::string>& a_missingPlugins, bool a_hud = false)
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
			(a_hud ? g_hudItems : g_items)[id] = a_tag;
			REX::INFO("{}: {}|{:X} = {:08X} (form type {}{}{}) -> \"{}\"", a_source, it->second.name, *local, id,
				static_cast<std::uint32_t>(form->GetFormType()), editorID && *editorID ? ", " : "", editorID ? editorID : "", a_tag);
		}

		// "Plugin.esm|FormID = RRGGBB" in [ItemColors]; a_note is the line's comment.
		void AddItemColor(const std::string& a_key, const std::string& a_value, const std::string& a_note, const std::string& a_source,
			std::unordered_set<std::string>& a_missingPlugins)
		{
			const auto bar = a_key.rfind('|');
			const auto color = ParseColor(a_value);
			const auto local = bar == std::string::npos ? std::nullopt : ParseHex(Trim(std::string_view(a_key).substr(bar + 1)));
			if (!color || !local) {
				REX::WARN("{}: \"{} = {}\" is not Plugin.esm|FormID = RRGGBB", a_source, a_key, a_value);
				return;
			}
			const auto pluginName = Trim(std::string_view(a_key).substr(0, bar));
			const bool user = Lower(a_source) == Lower(kUserFile);
			if (user) {
				std::erase_if(g_userFile, [&](const UserLine& a_line) { return a_line.local == *local && Lower(a_line.plugin) == Lower(pluginName); });
				g_userFile.push_back({ pluginName, *local, *color, a_note });
			}
			const auto it = g_plugins.find(Lower(pluginName));
			if (it == g_plugins.end()) {
				if (a_missingPlugins.insert(Lower(pluginName)).second) {
					REX::INFO("{}: {} isn't loaded; its items are skipped", a_source, pluginName);
				}
				return;
			}
			const auto id = RuntimeID(it->second, *local);
			if (!RE::TESForm::LookupByID(id)) {
				REX::WARN("{}: {}|{:X} is {:08X} in this load order, but there is no such form", a_source, it->second.name, *local, id);
				return;
			}
			(user ? g_userColors : g_itemColors)[id] = *color;
			if (Settings::Get().debugLog) {
				REX::INFO("{}: {}|{:X} = {:08X} -> color {:06X}", a_source, it->second.name, *local, id, *color);
			}
		}

		// "Plugin.esm|FormID = class [| fallback ...], RRGGBB" in [ItemIcons]: one item's icon and color.
		void AddItemIcon(const std::string& a_key, const std::string& a_value, const std::string& a_source,
			std::unordered_set<std::string>& a_missingPlugins)
		{
			const auto bar = a_key.rfind('|');
			const auto local = bar == std::string::npos ? std::nullopt : ParseHex(Trim(std::string_view(a_key).substr(bar + 1)));
			if (!local) {
				REX::WARN("{}: \"{} = {}\" is not Plugin.esm|FormID = icon class, RRGGBB", a_source, a_key, a_value);
				return;
			}
			Variant variant;
			if (!ParseLook(a_key, a_value, a_source, variant)) {
				return;
			}
			const auto pluginName = Trim(std::string_view(a_key).substr(0, bar));
			const auto it = g_plugins.find(Lower(pluginName));
			if (it == g_plugins.end()) {
				if (a_missingPlugins.insert(Lower(pluginName)).second) {
					REX::INFO("{}: {} isn't loaded; its items are skipped", a_source, pluginName);
				}
				return;
			}
			const auto id = RuntimeID(it->second, *local);
			if (!RE::TESForm::LookupByID(id)) {
				REX::WARN("{}: {}|{:X} is {:08X} in this load order, but there is no such form", a_source, it->second.name, *local, id);
				return;
			}
			// Lines with the same icon and color share an id, and so one copy of each tag.
			const auto same = std::ranges::find_if(g_itemIcons, [&](const auto& a_other) {
				const auto& o = a_other.second;
				return o.iconClasses == variant.iconClasses && o.color == variant.color && o.damageColor == variant.damageColor &&
				       o.colorNext == variant.colorNext;
			});
			if (const auto old = g_itemIcons.find(id); old != g_itemIcons.end()) {
				REX::INFO("{}: {}|{:X} already has an icon ({}); this line comes after it", a_source, it->second.name, *local, old->second.source);
				return;
			}
			variant.id = same != g_itemIcons.end() ? same->second.id : "i" + std::to_string(g_itemIcons.size() + 1);
			variant.text = a_key;
			variant.source = a_source;
			if (Settings::Get().debugLog) {
				REX::INFO("{}: {}|{:X} = {:08X} -> icon {} ({})", a_source, it->second.name, *local, id, variant.id, a_value);
			}
			g_itemIcons.emplace(id, std::move(variant));
		}

		// The plugin and local FormID of a runtime FormID; nullopt for a form made during the game.
		std::optional<std::pair<std::string, std::uint32_t>> PluginOf(std::uint32_t a_formID)
		{
			const auto top = a_formID >> 24;
			if (top == 0xFF) {
				return std::nullopt;
			}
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
			if (it == table->end()) {
				return std::nullopt;
			}
			return std::pair{ it->second, local };
		}

		bool WriteUserFile(const std::vector<UserLine>& a_lines)
		{
			const auto path = std::filesystem::path("Data/SFSE/Plugins/StarUIInjector") / kUserFile;
			std::string text =
				"; StarUI Injector SF: the icon colors picked in game (the color picker's key, F3 unless\n"
				"; iColorPickerKey in StarUIInjectorSF.ini says otherwise, over an item in a StarUI menu).\n"
				"; Plugin|local FormID = RRGGBB ; the item's name. These colors come before the rule files'.\n"
				"; The plugin rewrites this file each time a color is picked.\n"
				"\n"
				"[ItemColors]\n";
			for (const auto& line : a_lines) {
				text += std::format("{}|{:X} = {:06X}", line.plugin, line.local, line.color);
				if (!line.note.empty()) {
					text += " ; " + line.note;
				}
				text += "\n";
			}
			std::error_code ec;
			std::filesystem::create_directories(path.parent_path(), ec);
			std::ofstream file(path, std::ios::binary | std::ios::trunc);
			if (!file || !file.write(text.data(), static_cast<std::streamsize>(text.size()))) {
				REX::ERROR("Could not write {}", path.string());
				return false;
			}
			return true;
		}
	}

	void Load()
	{
		g_hudItems.clear();
		g_hudPatterns.clear();
		g_tags.clear();
		g_items.clear();
		g_patterns.clear();
		g_colors.clear();
		g_variantRules.clear();
		g_itemIcons.clear();
		{
			const std::scoped_lock lock(g_composedLock);
			g_composed.clear();
		}
		g_nameIconRules.clear();
		g_damageColors.clear();
		{
			const std::scoped_lock lock(g_userLock);
			g_userFile.clear();
			g_userColors.clear();
			g_itemColors.clear();
		}
		g_wantsQuest = false;
		g_istSkipped = 0;
		g_facts.clear();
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
					const auto file = entry.path().filename().string();
					if (!Settings::Get().iconSortingTags && Lower(file) == Lower(IstIcons::kLibraryFile)) {
						continue;  // made from IconSortingTags' fonts, which are off
					}
					g_iconLibraries.push_back(file);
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
			std::string section, key, value, source, note;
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
				std::string note;
				if (const auto comment = line.find(';'); comment != std::string::npos) {
					note = Trim(std::string_view(line).substr(comment + 1));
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
				lines.push_back({ section, Trim(std::string_view(line).substr(0, eq)), Trim(std::string_view(line).substr(eq + 1)), source,
					std::move(note) });
			}
		}
		for (const auto& line : lines) {
			if (line.section == "tags") {
				AddTag(line.key, line.value, line.source);
			}
		}
		std::unordered_set<std::string> missingPlugins;
		for (const auto& line : lines) {
			if (line.section == "hud") {
				// Only a basename is permitted, never a relative path or URL.
				if (line.value.empty() || line.value.size() > 80 || line.value.find_first_not_of(
						"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != std::string::npos) {
					REX::WARN("{}: invalid HUD icon name {}", line.source, line.value);
					continue;
				}
				if (line.key.contains('|')) {
					AddItem(line.key, line.value, line.source, missingPlugins, true);
					continue;
				}
				const auto parts = Split(line.key, ':');
				if (parts.size() != 2 || parts[0].size() != 4 || parts[1].empty()) {
					REX::WARN("{}: expected TYPE:EditorID pattern or Plugin.esm|FormID in [HUD]", line.source);
					continue;
				}
				g_hudPatterns.push_back({ Lower(parts[0]), Lower(parts[1]), line.value });
			} else if (line.section == "items") {
				AddItem(line.key, line.value, line.source, missingPlugins);
			} else if (line.section == "editorids" || line.section == "names") {
				AddPattern(line.key, line.value, line.section == "names", false, line.source);
			} else if (line.section == "colors" || line.section == "namecolors") {
				AddPattern(line.key, line.value, line.section == "namecolors", true, line.source);
			} else if (line.section == "variants") {
				AddVariant(line.key, line.value, line.source);
			} else if (line.section == "itemicons") {
				AddItemIcon(line.key, line.value, line.source, missingPlugins);
			} else if (line.section == "nameicons") {
				AddNameIcon(line.key, line.value, line.source);
			} else if (line.section == "damagecolors") {
				AddDamageColor(line.key, line.value, line.source);
			} else if (line.section == "itemcolors") {
				const std::scoped_lock lock(g_userLock);
				AddItemColor(line.key, line.value, line.note, line.source, missingPlugins);
			} else if (line.section != "tags") {
				REX::WARN("{}: \"{}\" is outside [Tags], [Items], [EditorIDs], [Names], [Colors], [NameColors], [ItemColors], [ItemIcons], "
						  "[Variants], [NameIcons], [DamageColors] and [HUD]",
					line.source, line.key);
			}
		}
		REX::INFO("Rules: {} files, {} tags, {} items, {} tag patterns, {} color patterns, {} item colors, {} item icons, {} variants, {} name icons",
			files.size(), g_tags.size(), g_items.size(), g_patterns.size(), g_colors.size(), g_itemColors.size(), g_itemIcons.size(),
			g_variantRules.size(), g_nameIconRules.size());
		if (!g_userFile.empty()) {
			REX::INFO("{}: {} colors picked in game ({} for items in this load order)", kUserFile, g_userFile.size(), g_userColors.size());
		}
		if (g_istSkipped) {
			REX::INFO("{} rules with only IconSortingTags' icons left out (bIconSortingTags = 0)", g_istSkipped);
		}
	}

	std::string HudIcon(std::uint32_t a_id, std::string_view a_type, std::string_view a_editorID)
	{
		if (const auto it = g_hudItems.find(a_id); it != g_hudItems.end()) {
			return it->second;
		}
		for (const auto& pattern : g_hudPatterns) {
			if (pattern.type == a_type && GlobMatch(pattern.glob, a_editorID)) {
				return pattern.icon;
			}
		}
		return {};
	}

	const std::string* TagFor(std::uint32_t a_formID)
	{
		if (const auto it = g_items.find(a_formID); it != g_items.end()) {
			return &it->second;
		}
		if (g_patterns.empty()) {
			return nullptr;
		}
		const std::scoped_lock lock(g_matchLock);
		if (const auto it = g_matched.find(a_formID); it != g_matched.end()) {
			return it->second;
		}
		std::string        text;
		const auto*        rule = FirstMatch(g_patterns, a_formID, &text);
		const std::string* tag = rule ? &rule->tag : nullptr;
		if (rule && Settings::Get().debugLog) {
			REX::INFO("{:08X} ({}, {} \"{}\") matches \"{}\" ({}) -> \"{}\"", a_formID, Describe(a_formID), rule->byName ? "name" : "EditorID",
				text, rule->glob, rule->source, rule->tag);
		}
		g_matched.emplace(a_formID, tag);
		return tag;
	}

	std::string_view DamageFamily(std::uint32_t a_damage)
	{
		const bool energy = a_damage & kEnergy, electric = a_damage & kElectric, physical = a_damage & kPhysical;
		return a_damage & kEM                    ? "em" :
		       physical && (energy || electric) ? "particle" :
		       energy                           ? "energy" :
		       electric                         ? "electric" :
		       physical                         ? "physical" :
		                                          "";
	}

	std::optional<std::uint32_t> DamageColor(std::uint32_t a_damage)
	{
		const auto family = std::string(DamageFamily(a_damage));
		if (family.empty()) {
			return std::nullopt;
		}
		if (const auto it = g_damageColors.find(family); it != g_damageColors.end()) {
			return it->second;
		}
		if (family == "electric") {
			if (const auto it = g_damageColors.find("energy"); it != g_damageColors.end()) {
				return it->second;
			}
		}
		return std::nullopt;
	}

	std::optional<std::uint32_t> UserColor(std::uint32_t a_formID)
	{
		const std::scoped_lock lock(g_userLock);
		if (const auto it = g_userColors.find(a_formID); it != g_userColors.end()) {
			return it->second;
		}
		return std::nullopt;
	}

	std::optional<std::uint32_t> ColorFor(std::uint32_t a_formID)
	{
		if (const auto color = UserColor(a_formID)) {
			return color;
		}
		return RuleColorFor(a_formID);
	}

	bool SetUserColor(std::uint32_t a_formID, std::optional<std::uint32_t> a_color)
	{
		const auto            where = PluginOf(a_formID);
		const auto            name = Name(a_formID);
		std::vector<UserLine> lines;
		{
			const std::scoped_lock lock(g_userLock);
			if (a_color) {
				g_userColors[a_formID] = *a_color;
			} else {
				g_userColors.erase(a_formID);
			}
			if (!where) {
				REX::WARN("{:08X} (\"{}\") was made during the game, so its color can't be saved; it lasts until the game is closed", a_formID, name);
				return false;
			}
			const auto line = std::ranges::find_if(g_userFile, [&](const UserLine& a_line) {
				return a_line.local == where->second && Lower(a_line.plugin) == Lower(where->first);
			});
			if (!a_color) {
				if (line != g_userFile.end()) {
					g_userFile.erase(line);
				}
			} else if (line != g_userFile.end()) {
				line->color = *a_color;
				line->note = name;
			} else {
				g_userFile.push_back({ where->first, where->second, *a_color, name });
			}
			lines = g_userFile;
		}
		return WriteUserFile(lines);
	}

	std::optional<std::uint32_t> RuleColorFor(std::uint32_t a_formID)
	{
		{
			const std::scoped_lock lock(g_userLock);
			if (const auto it = g_itemColors.find(a_formID); it != g_itemColors.end()) {
				return it->second;
			}
		}
		if (g_colors.empty()) {
			return std::nullopt;
		}
		const std::scoped_lock lock(g_matchLock);
		if (const auto it = g_colored.find(a_formID); it != g_colored.end()) {
			return it->second;
		}
		std::string                  text;
		const auto*                  rule = FirstMatch(g_colors, a_formID, &text);
		std::optional<std::uint32_t> color;
		if (rule) {
			color = rule->color;
			if (Settings::Get().debugLog) {
				REX::INFO("{:08X} ({}, {} \"{}\") matches \"{}\" ({}) -> color {:06X}", a_formID, Describe(a_formID),
					rule->byName ? "name" : "EditorID", text, rule->glob, rule->source, rule->color);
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

	std::size_t ColorCount()
	{
		const std::scoped_lock lock(g_userLock);
		return g_colors.size() + g_itemColors.size() + g_userColors.size();
	}

	const Variant* VariantFor(const Entry& a_entry)
	{
		const Variant* icon = nullptr;  // a "next" line the item meets: its icon, the color of a line below
		if (const auto it = g_itemIcons.find(a_entry.formID); it != g_itemIcons.end()) {
			if (!it->second.colorNext) {
				return &it->second;
			}
			icon = &it->second;
		}
		if (g_variantRules.empty() || a_entry.tag.empty()) {
			return icon;
		}
		const auto  tag = Lower(a_entry.tag);
		const auto* facts = static_cast<const Facts*>(nullptr);
		for (const auto& rule : g_variantRules) {
			if (std::ranges::none_of(rule.tagGlobs, [&](const std::string& a_glob) { return GlobMatch(a_glob, tag); })) {
				continue;
			}
			if (icon && rule.variant.colorNext) {
				continue;  // the icon is chosen; only a line with a color counts now
			}
			if (!facts) {
				facts = &FactsFor(a_entry.formID);
			}
			if (!MeetsAll(rule.conditions, a_entry, *facts)) {
				continue;
			}
			if (!icon && rule.variant.colorNext) {
				icon = &rule.variant;
				continue;
			}
			if (!icon) {
				return &rule.variant;
			}
			const std::scoped_lock lock(g_composedLock);
			auto [it, added] = g_composed.try_emplace({ icon->id, rule.variant.id });
			if (added) {
				auto& variant = it->second;
				variant.id = icon->id + rule.variant.id;
				variant.iconClasses = icon->iconClasses;
				variant.color = rule.variant.color;
				variant.damageColor = rule.variant.damageColor;
				variant.text = icon->text + " with the color of " + rule.variant.text;
				variant.source = icon->source;
			}
			return &it->second;
		}
		return icon;  // no line below with a color: the tag's own
	}

	namespace
	{
		// The first character of a UTF-8 text.
		std::string_view FirstChar(std::string_view a_text)
		{
			const auto lead = static_cast<unsigned char>(a_text.empty() ? '\0' : a_text[0]);
			return a_text.substr(0, lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4);
		}

		// Whether a text starts with a picture of its own: a private use character (U+E000 to U+F8FF),
		// but not IconSortingTags' small arrows and plus (U+F2C3 to U+F2C5), which go with the icon
		// before them.
		bool StartsPicture(std::string_view a_text)
		{
			const auto ch = FirstChar(a_text);
			if (ch.size() != 3) {
				return false;
			}
			const auto byte = [&](std::size_t i) { return static_cast<std::uint32_t>(static_cast<unsigned char>(ch[i])); };
			const auto code = (byte(0) & 0x0F) << 12 | (byte(1) & 0x3F) << 6 | (byte(2) & 0x3F);
			return code >= 0xE000 && code <= 0xF8FF && !(code >= 0xF2C3 && code <= 0xF2C5);
		}

		// An icon's characters with a space after each picture (letterSpacing on its last character), so
		// two pictures stand as far apart as two icons, and O2 and its arrow stay together.
		std::string Spaced(std::string_view a_text, std::uint32_t a_spacing)
		{
			std::string html;
			while (!a_text.empty()) {
				const auto ch = FirstChar(a_text);
				a_text.remove_prefix(ch.size());
				if (a_spacing && (a_text.empty() || StartsPicture(a_text))) {
					html += std::format("<font letterSpacing='{}'>{}</font>", a_spacing, ch);
				} else {
					html += ch;
				}
			}
			return html;
		}
	}

	std::string NameIcons(const Entry& a_entry, std::size_t a_max, std::uint32_t a_spacing)
	{
		if (g_nameIconRules.empty() || a_max == 0) {
			return {};
		}
		const auto&                     facts = FactsFor(a_entry.formID);
		std::string                     html;
		std::unordered_set<std::string> shown;  // each icon's first character: two effects of one kind show once
		for (const auto& rule : g_nameIconRules) {
			if (shown.size() >= a_max) {
				break;
			}
			const auto& text = rule.character;
			const std::string head(FirstChar(text));
			if (shown.contains(head) || !MeetsAll(rule.conditions, a_entry, facts)) {
				continue;
			}
			shown.insert(head);
			const auto icon = Spaced(text, a_spacing);
			html += rule.color ? std::format("<font color='#{:06X}'>{}</font>", *rule.color, icon) : icon;
		}
		return html;
	}

	std::size_t VariantCount() { return g_variantRules.size() + g_itemIcons.size(); }
	std::size_t NameIconCount() { return g_nameIconRules.size(); }
	bool        WantsQuestItems() { return g_wantsQuest; }

	std::string EditorID(std::uint32_t a_formID)
	{
		const auto* form = RE::TESForm::LookupByID(a_formID);
		const char* editorID = form ? form->GetFormEditorID() : nullptr;
		return editorID ? editorID : "";
	}

	const std::vector<std::string>& IconLibraries() { return g_iconLibraries; }

	std::size_t PatternCount() { return g_patterns.size(); }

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
