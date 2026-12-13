#include "Injector.h"

#include "Rules.h"
#include "Settings.h"

namespace SUII::Injector
{
	namespace
	{
		using Value = RE::Scaleform::GFx::Value;
		using Root = RE::Scaleform::GFx::ASMovieRootBase;
		using Clock = std::chrono::steady_clock;

		constexpr auto kFormTags = "M8r.Starfield.Model.FormTags";
		constexpr auto kMarker = "__starUIInjectorCount";  // set on a list's rawEntries once every entry is done

		// How a menu's list is found again each time: a member path for GetVariable, or, when instance
		// names don't resolve that way, the child indices from root.
		struct ListRef
		{
			std::string               path;
			std::vector<std::int32_t> indices;
			bool                      byPath{ false };
		};

		enum class TableAccess
		{
			kNone,
			kGetVariable,  // GetVariable("M8r.Starfield.Model.FormTags")
			kConstructor   // a new FormTags(), then its constructor (the class)
		};

		struct MenuState
		{
			const char*          name;
			const void*          movie{ nullptr };  // identity only, never dereferenced
			Clock::time_point    openedAt{};
			bool                 checked{ false };
			bool                 starUI{ false };
			std::uint32_t        tableTries{ 0 };
			Clock::time_point    lastTableTry{};
			TableAccess          access{ TableAccess::kNone };
			std::vector<ListRef> lists;
			std::uint32_t        searches{ 0 };
			Clock::time_point    lastSearch{};
			Clock::time_point    lastFullPass{};
			bool                 iconsChecked{ false };
			bool                 probed{ false };  // once per game session
			std::unordered_set<std::string> missingTags;
		};

		std::array<MenuState, 3> g_menus{ { { "InventoryMenu" }, { "ContainerMenu" }, { "BarterMenu" } } };

		// ------------------------------------------------------------------ values
		std::string Narrow(const wchar_t* a_text)
		{
			std::string out;
			for (; a_text && *a_text; ++a_text) {
				out.push_back(*a_text < 0x80 ? static_cast<char>(*a_text) : '?');
			}
			return out;
		}

		std::string Str(const Value& a_value)
		{
			if (a_value.IsString()) {
				const char* s = a_value.GetString();
				return s ? s : "";
			}
			if (a_value.IsStringW()) {
				return Narrow(a_value.GetStringW());
			}
			if (a_value.IsUndefined()) {
				return "<undefined>";
			}
			if (a_value.IsInt()) {
				return std::to_string(a_value.GetInt());
			}
			if (a_value.IsUInt()) {
				return std::to_string(a_value.GetUInt());
			}
			if (a_value.IsNumber()) {
				return std::format("{}", a_value.GetNumber());
			}
			if (a_value.IsBoolean()) {
				return a_value.GetBoolean() ? "true" : "false";
			}
			if (a_value.IsObject()) {
				return "<object>";
			}
			return std::format("<type {}>", static_cast<std::int32_t>(a_value.GetType()));
		}

		std::optional<std::uint32_t> UInt(const Value& a_value)
		{
			if (a_value.IsUInt()) {
				return a_value.GetUInt();
			}
			if (a_value.IsInt()) {
				return static_cast<std::uint32_t>(a_value.GetInt());
			}
			if (a_value.IsNumber()) {
				const auto n = a_value.GetNumber();
				if (n >= 0 && n <= 4294967295.0) {
					return static_cast<std::uint32_t>(n);
				}
			}
			return std::nullopt;
		}

		std::string ClassOf(Value& a_value)
		{
			Value text;
			if (a_value.IsObject() && a_value.Invoke("toString", &text) && (text.IsString() || text.IsStringW())) {
				return Str(text);
			}
			return "?";
		}

		struct Collect : Value::ArrayVisitor
		{
			std::vector<Value> items;
			void Visit(std::uint32_t, const Value& a_value) override { items.push_back(a_value); }
		};

		// ------------------------------------------------------------------ StarUI's tag table
		// The FormTags class: first as a variable path, else through an instance's constructor.
		bool FormTagsClass(Root* a_root, MenuState& a_menu, Value* a_class, std::string* a_report)
		{
			if (a_menu.access != TableAccess::kConstructor) {
				if (a_root->GetVariable(a_class, kFormTags) && a_class->IsObject()) {
					a_menu.access = TableAccess::kGetVariable;
					return true;
				}
				if (a_report) {
					*a_report += std::format("GetVariable(\"{}\") gave {}; ", kFormTags, Str(*a_class));
				}
			}
			Value instance;
			a_root->CreateObject(&instance, kFormTags);
			if (!instance.IsObject()) {
				if (a_report) {
					*a_report += std::format("CreateObject(\"{}\") gave {}", kFormTags, Str(instance));
				}
				return false;
			}
			if (!instance.GetMember("constructor", a_class) || !a_class->IsObject()) {
				if (a_report) {
					*a_report += std::format("its constructor is {}", Str(*a_class));
				}
				return false;
			}
			a_menu.access = TableAccess::kConstructor;
			return true;
		}

		bool TagTable(Root* a_root, MenuState& a_menu, Value* a_class, Value* a_table, std::string* a_report = nullptr)
		{
			if (!FormTagsClass(a_root, a_menu, a_class, a_report)) {
				return false;
			}
			if (!a_class->GetMember("tagsToClass", a_table) || !a_table->IsObject()) {
				if (a_report) {
					*a_report += std::format("FormTags.tagsToClass is {}", Str(*a_table));
				}
				return false;
			}
			return true;
		}

		void AddTags(Root* a_root, MenuState& a_menu, Value& a_table)
		{
			for (const auto& tag : Rules::Tags()) {
				Value existing;
				if (a_table.GetMember(tag.name, &existing) && existing.IsObject()) {
					Value cls;
					existing.GetMember("cls", &cls);
					REX::INFO("{}: StarUI already has tag \"{}\" ({}); the rule files' version ({}) replaces it", a_menu.name, tag.name, Str(cls),
						tag.iconClass);
				}
				Value def;
				a_root->CreateObject(&def);
				if (!def.IsObject()) {
					REX::WARN("{}: could not create an object for tag \"{}\"", a_menu.name, tag.name);
					continue;
				}
				def.SetMember("cls", Value(tag.iconClass.c_str()));
				def.SetMember("color", Value(static_cast<std::int32_t>(tag.color)));
				def.SetMember("sort", Value(static_cast<std::int32_t>(tag.sort)));
				if (!a_table.SetMember(tag.name, def)) {
					REX::WARN("{}: could not add tag \"{}\" to StarUI's table", a_menu.name, tag.name);
				}
			}
			REX::INFO("{}: added {} tags to StarUI's table", a_menu.name, Rules::Tags().size());
		}

		// Asks StarUI for each rule tag's icon, as a row would, and logs what comes back.
		void CheckIcons(MenuState& a_menu, Value& a_class)
		{
			std::unordered_set<std::string> used;
			for (const auto& tag : Rules::Tags()) {
				used.insert(tag.name);
			}
			for (const auto& name : used) {
				Value       icon;
				const Value args[]{ Value(name.c_str()), Value(static_cast<std::int32_t>(26)), Value(false) };
				const bool  called = a_class.Invoke("getIconByTag", &icon, args, 3);
				if (!called) {
					REX::WARN("{}: FormTags.getIconByTag(\"{}\") could not be called", a_menu.name, name);
				} else if (!icon.IsObject()) {
					REX::WARN("{}: no icon for tag \"{}\" (StarUI's icon library has no such class, or it isn't loaded yet)", a_menu.name, name);
				} else {
					REX::INFO("{}: tag \"{}\" has an icon ({})", a_menu.name, name, ClassOf(icon));
				}
			}
		}

		// ------------------------------------------------------------------ finding the lists
		struct Search
		{
			std::vector<ListRef> found;
			std::int32_t         budget{ 4000 };
		};

		void Walk(Value& a_object, const std::string& a_path, std::vector<std::int32_t>& a_indices, std::uint32_t a_depth, Search& a_search)
		{
			if (--a_search.budget < 0) {
				return;
			}
			Value entries;
			if (a_object.GetMember("rawEntries", &entries) && entries.IsArray()) {
				a_search.found.push_back({ a_path, a_indices, false });
				return;  // a list's entry clips hold no lists
			}
			if (a_depth >= 12) {
				return;
			}
			Value count;
			if (!a_object.GetMember("numChildren", &count)) {
				return;
			}
			const auto n = UInt(count).value_or(0);
			for (std::uint32_t i = 0; i < n && i < 512; ++i) {
				Value       child;
				const Value index(static_cast<std::int32_t>(i));
				if (!a_object.Invoke("getChildAt", &child, &index, 1) || !child.IsDisplayObject()) {
					continue;
				}
				Value name;
				child.GetMember("name", &name);
				a_indices.push_back(static_cast<std::int32_t>(i));
				Walk(child, a_path + "." + Str(name), a_indices, a_depth + 1, a_search);
				a_indices.pop_back();
			}
		}

		bool Resolve(Root* a_root, const ListRef& a_ref, Value* a_list)
		{
			if (a_ref.byPath) {
				return a_root->GetVariable(a_list, a_ref.path.c_str()) && a_list->IsDisplayObject();
			}
			Value node;
			if (!a_root->GetVariable(&node, "root") || !node.IsObject()) {
				return false;
			}
			for (const auto i : a_ref.indices) {
				Value       child;
				const Value index(i);
				if (!node.Invoke("getChildAt", &child, &index, 1) || !child.IsDisplayObject()) {
					return false;
				}
				node = child;
			}
			*a_list = node;
			return true;
		}

		void FindLists(Root* a_root, MenuState& a_menu)
		{
			Value stage;
			if (!a_root->GetVariable(&stage, "root") || !stage.IsObject()) {
				REX::WARN("{}: no root", a_menu.name);
				return;
			}
			Search                    search;
			std::vector<std::int32_t> indices;
			Walk(stage, "root", indices, 0, search);
			for (auto& ref : search.found) {
				Value byPath, entries;
				ref.byPath = a_root->GetVariable(&byPath, ref.path.c_str()) && byPath.IsDisplayObject() && byPath.GetMember("rawEntries", &entries) &&
				             entries.IsArray();
				Value list;
				const std::string type = Resolve(a_root, ref, &list) ? ClassOf(list) : "?";
				REX::INFO("{}: list {} {} (found by {})", a_menu.name, ref.path, type, ref.byPath ? "path" : "child indices");
			}
			if (search.found.empty() && a_menu.searches == 1) {
				REX::INFO("{}: no list yet ({} display objects looked at, root is {})", a_menu.name, 4000 - std::max(search.budget, 0), ClassOf(stage));
			}
			a_menu.lists = std::move(search.found);
		}

		// ------------------------------------------------------------------ entries
		void Probe(MenuState& a_menu, const ListRef& a_ref, const std::vector<Value>& a_entries)
		{
			const auto limit = Settings::Get().probeLimit;
			REX::INFO("{}: {} has {} entries{}", a_menu.name, a_ref.path, a_entries.size(),
				a_entries.size() > limit ? std::format(" (logging the first {})", limit) : std::string());
			std::uint32_t i = 0;
			for (const auto& entry : a_entries) {
				if (i >= limit) {
					break;
				}
				Value fid, name, starName, filter, parsed, tag;
				entry.GetMember("uFormID", &fid);
				entry.GetMember("sName", &name);
				entry.GetMember("_starUI_sName", &starName);
				entry.GetMember("iFilterFlag", &filter);
				const bool  hasParsed = entry.GetMember("_starUIParsed", &parsed) && parsed.IsObject();
				if (hasParsed) {
					parsed.GetMember("tag", &tag);
				}
				const auto        id = UInt(fid);
				const std::string rule = id && Rules::TagFor(*id) ? " rule \"" + *Rules::TagFor(*id) + "\"" : "";
				const std::string other = starName.IsUndefined() ? "" : " shown as \"" + Str(starName) + "\"";
				REX::INFO("  [{}] {} {} \"{}\"{} filter {} StarUI tag {}{}", i, id ? std::format("{:08X}", *id) : "no-uFormID(" + Str(fid) + ")",
					id ? Rules::Describe(*id) : "?", Str(name), other, Str(filter), hasParsed ? "\"" + Str(tag) + "\"" : "<not parsed yet>", rule);
				++i;
			}
		}

		// Sets the rule tags on one list's entries. a_table gives StarUI's tag table (fetched only when a
		// pass is needed). Returns how many entries changed.
		template <class GetTable>
		std::uint32_t Retag(MenuState& a_menu, Value& a_list, GetTable&& a_getTable, const ListRef& a_ref, bool a_force)
		{
			Value entries;
			if (!a_list.GetMember("rawEntries", &entries) || !entries.IsArray()) {
				return 0;
			}
			Value length, marker;
			entries.GetMember("length", &length);
			const auto count = UInt(length).value_or(0);
			if (!a_force && entries.GetMember(kMarker, &marker) && UInt(marker) == count) {
				return 0;  // nothing new since the last pass
			}
			Value* table = a_getTable();
			if (!table) {
				return 0;
			}
			auto& a_table = *table;
			Collect collect;
			entries.VisitElements(&collect);

			if (Settings::Get().probeLog && !a_menu.probed) {
				Probe(a_menu, a_ref, collect.items);
			}

			std::uint32_t changed = 0, unparsed = 0, matched = 0;
			for (auto& entry : collect.items) {
				if (!entry.IsObject()) {
					continue;
				}
				Value fid, parsed;
				entry.GetMember("uFormID", &fid);
				const auto id = UInt(fid);
				if (!id) {
					continue;
				}
				const auto* want = Rules::TagFor(*id);
				if (!want) {
					continue;
				}
				++matched;
				if (!entry.GetMember("_starUIParsed", &parsed) || !parsed.IsObject()) {
					++unparsed;  // StarUI hasn't tagged it yet; the next pass will
					continue;
				}
				Value tag;
				parsed.GetMember("tag", &tag);
				if (Str(tag) == *want) {
					continue;
				}
				Value def;
				if (!a_table.GetMember(*want, &def) || !def.IsObject()) {
					if (a_menu.missingTags.insert(*want).second) {
						REX::WARN("{}: no tag \"{}\" in StarUI's table or the rule files ({})", a_menu.name, *want, Rules::Describe(*id));
					}
					continue;
				}
				parsed.SetMember("tag", Value(want->c_str()));
				parsed.SetMember("tagDef", def);
				++changed;
				if (Settings::Get().debugLog) {
					REX::INFO("{}: {:08X} ({}) \"{}\" -> \"{}\"", a_menu.name, *id, Rules::Describe(*id), Str(tag), *want);
				}
			}
			if (unparsed == 0) {
				entries.SetMember(kMarker, Value(count));
			}
			if (changed) {
				a_list.Invoke("InvalidateData");
				if (Settings::Get().debugLog) {
					REX::INFO("{}: {} retagged {} of {} entries ({} with rules)", a_menu.name, a_ref.path, changed, count, matched);
				}
			}
			return changed;
		}

		// ------------------------------------------------------------------ per menu
		void UpdateMenu(RE::UI* a_ui, MenuState& a_menu, const RE::BSFixedString& a_name)
		{
			if (!a_ui->IsMenuOpen(a_name)) {
				a_menu.movie = nullptr;
				return;
			}
			const auto movie = a_ui->GetMenuMovie(a_name);
			if (!movie || !movie->asMovieRoot) {
				return;
			}
			auto*      root = movie->asMovieRoot.get();
			const auto now = Clock::now();
			if (a_menu.movie != movie.get()) {
				const bool probed = a_menu.probed;
				a_menu = MenuState{ a_menu.name };
				a_menu.probed = probed;
				a_menu.movie = movie.get();
				a_menu.openedAt = now;
			}
			if (now - a_menu.openedAt < 300ms) {
				return;  // let the menu and StarUI set themselves up
			}

			if (!a_menu.checked) {
				if (a_menu.tableTries >= 5 || now - a_menu.lastTableTry < 1s) {
					return;
				}
				++a_menu.tableTries;
				a_menu.lastTableTry = now;
				std::string report;
				Value       formTags, table;
				if (!TagTable(root, a_menu, &formTags, &table, &report)) {
					if (a_menu.tableTries == 5) {
						REX::INFO("{}: StarUI's tag table not found, so the plugin leaves this menu alone ({})", a_menu.name, report);
					}
					return;
				}
				a_menu.checked = true;
				a_menu.starUI = true;
				REX::INFO("{}: StarUI's tag table found ({})", a_menu.name,
					a_menu.access == TableAccess::kGetVariable ? "by its class path" : "through an instance's constructor");
				AddTags(root, a_menu, table);
			}

			if (a_menu.lists.empty()) {
				if (a_menu.searches >= 5 || now - a_menu.lastSearch < 1s) {
					return;
				}
				++a_menu.searches;
				a_menu.lastSearch = now;
				FindLists(root, a_menu);
				if (a_menu.lists.empty()) {
					return;
				}
			}

			// StarUI's class and table, fetched at most once a frame and only when a list needs a pass.
			Value formTags, table;
			bool  fetched = false, ok = false;
			auto  getTable = [&]() -> Value* {
				if (!fetched) {
					fetched = true;
					ok = TagTable(root, a_menu, &formTags, &table);
				}
				return ok ? &table : nullptr;
			};

			if (!a_menu.iconsChecked && getTable()) {
				a_menu.iconsChecked = true;
				CheckIcons(a_menu, formTags);
			}

			// A full pass every 2 seconds catches entries the game changed in place; in between, only
			// lists whose entries changed are looked at.
			const bool force = now - a_menu.lastFullPass > 2s;
			if (force) {
				a_menu.lastFullPass = now;
			}
			bool anyList = false;
			for (const auto& ref : a_menu.lists) {
				Value list;
				if (!Resolve(root, ref, &list)) {
					continue;
				}
				anyList = true;
				Retag(a_menu, list, getTable, ref, force);
			}
			if (Settings::Get().probeLog && !a_menu.probed && anyList) {
				a_menu.probed = true;
			}
			if (!anyList) {
				a_menu.lists.clear();  // look for them again
				a_menu.searches = 0;
			}
		}
	}

	void Update()
	{
		auto* ui = RE::UI::GetSingleton();
		if (!ui) {
			return;
		}
		static const RE::BSFixedString names[]{ RE::BSFixedString("InventoryMenu"), RE::BSFixedString("ContainerMenu"),
			RE::BSFixedString("BarterMenu") };
		for (std::size_t i = 0; i < g_menus.size(); ++i) {
			UpdateMenu(ui, g_menus[i], names[i]);
		}
	}
}
