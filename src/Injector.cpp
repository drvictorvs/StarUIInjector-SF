#include "Injector.h"
#include "Hud.h"

#include "Crosshair.h"
#include "Favorites.h"
#include "MoviePatch.h"
#include "OSF.h"
#include "QuestItems.h"
#include "Rules.h"
#include "SwfPatch.h"
#include "Settings.h"

// The picker's key: the keyboard's state, and whether the game's window is in front. CommonLibSF's
// REX doesn't wrap these, so they're imported the way it imports its own.
REX_W32_IMPORT(std::int16_t, GetAsyncKeyState, std::int32_t);
REX_W32_IMPORT(void*, GetForegroundWindow);
REX_W32_IMPORT(std::uint32_t, GetWindowThreadProcessId, void*, std::uint32_t*);
REX_W32_IMPORT(std::uint32_t, GetCurrentProcessId);

namespace SUII::Injector
{
	namespace
	{
		using Value = RE::Scaleform::GFx::Value;
		using Root = RE::Scaleform::GFx::ASMovieRootBase;
		using Clock = std::chrono::steady_clock;

		constexpr auto kFormTags = "M8r.Starfield.Model.FormTags";
		constexpr auto kDataManager = "Shared.AS3.Data.BSUIDataManager";
		constexpr auto kIconBase = "M8r.Starfield.Gfx.IconBaseAdapt";  // only StarUI's icon library defines it

		// How a menu's list is found again each time: a member path for GetVariable, or, when instance
		// names don't resolve that way, the child indices from root.
		struct ListRef
		{
			std::string               path;
			std::vector<std::int32_t> indices;
			bool                      byPath{ false };
			std::uint32_t             lastCount{ std::numeric_limits<std::uint32_t>::max() };
			Clock::time_point         lastPass{};
			Clock::time_point         countChanged{};  // when the list last showed another number of entries
			bool                      retry{ false };  // entries StarUI hadn't parsed yet: look again next frame
			bool                      items{ false };  // has shown entries with a uFormID
		};

		enum class TableAccess
		{
			kNone,
			kGetVariable,  // GetVariable("M8r.Starfield.Model.FormTags")
			kConstructor   // a new FormTags(), then its constructor (the class)
		};

		enum class IconState
		{
			kFindLibrary,  // looking for StarUI's icon library in the menu
			kLoading,      // the plugin's icon libraries are loading into its domain
			kReady
		};

		// One of the plugin's icon libraries, loading through a Loader added (hidden) to StarUI's
		// icon library under the name kLoaderPrefix + index.
		struct IconLoad
		{
			std::string              file;
			std::vector<std::string> urls;  // tried in turn
			std::size_t              url{ 0 };
			Clock::time_point        started{};
			bool                     done{ false };
		};

		constexpr auto kLoaderPrefix = "StarUIInjector_";

		struct MenuState
		{
			const char*          name;
			const void*          movie{ nullptr };  // identity only, never dereferenced
			const void*          movieRoot{ nullptr };  // the movie's ASMovieRootBase, identity only
			bool                 subscribed{ false };
			bool                 dataLogged{ false };
			bool                 parserLogged{ false };
			std::unordered_set<std::uint32_t> unparsedLogged;  // FormIDs already logged as not parsed by StarUI
			Clock::time_point    openedAt{};
			bool                 checked{ false };
			bool                 starUI{ false };
			std::uint32_t        tableTries{ 0 };
			Clock::time_point    lastTableTry{};
			TableAccess          access{ TableAccess::kNone };
			std::vector<ListRef> lists;
			std::uint32_t        searches{ 0 };
			Clock::time_point    lastSearch{};
			bool                 iconsChecked{ false };
			IconState            icons{ IconState::kFindLibrary };
			ListRef              library;  // StarUI's icon library (its root clip)
			std::uint32_t        librarySearches{ 0 };
			Clock::time_point    lastLibrarySearch{};
			std::vector<IconLoad> loads;
			bool                 tagsAdded{ false };
			bool                 iconRows{ false };  // its movie's rows draw the items' own icon tags (MoviePatch::IconRows)
			std::unordered_set<std::string> probed;  // lists already probed (with item entries), once per game session
			std::unordered_set<std::string> missingTags;
			bool                 itemLogged{ false };            // StarUI HUD's single item has asked the plugin
			std::unordered_set<std::uint32_t> itemsLogged;  // FormIDs of single items already logged
		};

		// StarUI Inventory's three menus, and the HUD, for StarUI HUD's loot list (in its rollover
		// activation widget, which the HUD imports: its FormTags is the HUD movie's).
		std::array<MenuState, 4> g_menus{ { { "InventoryMenu" }, { "ContainerMenu" }, { "BarterMenu" }, { "HUDMenu" } } };

		bool IsHud(const MenuState& a_menu) { return std::string_view(a_menu.name) == "HUDMenu"; }

		MenuState* MenuFor(const void* a_movie, const void* a_root)
		{
			for (auto& menu : g_menus) {
				if ((a_movie && menu.movie == a_movie) || (a_root && menu.movieRoot == a_root)) {
					return &menu;
				}
			}
			return nullptr;
		}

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

		// ApplicationDomain.hasDefinition, else getDefinition (which throws for a missing class).
		bool HasDefinition(Value* a_domain, const std::string& a_class)
		{
			if (!a_domain) {
				return false;
			}
			Value       result;
			const Value name(a_class.c_str());
			if (a_domain->Invoke("hasDefinition", &result, &name, 1)) {
				return result.IsBoolean() && result.GetBoolean();
			}
			return a_domain->Invoke("getDefinition", &result, &name, 1) && result.IsObject();
		}

		// The first of the tag's classes that StarUI's icon library domain has. Without the domain,
		// the first of StarUI's own classes.
		std::string PickClass(MenuState& a_menu, const Rules::Tag& a_tag, Value* a_domain)
		{
			const auto& classes = a_tag.iconClasses;
			if (a_domain) {
				for (const auto& cls : classes) {
					if (HasDefinition(a_domain, cls)) {
						if (&cls != &classes.front()) {
							REX::INFO("{}: tag \"{}\": no class {} in the menu; using {}", a_menu.name, a_tag.name, classes.front(), cls);
						}
						return cls;
					}
				}
				REX::WARN("{}: tag \"{}\": none of its classes is in the menu ({})", a_menu.name, a_tag.name, classes.front());
				return classes.back();
			}
			for (const auto& cls : classes) {
				if (cls.starts_with("M8r.")) {
					return cls;
				}
			}
			return classes.front();
		}

		void AddTags(Root* a_root, MenuState& a_menu, Value& a_table, Value* a_domain)
		{
			for (const auto& tag : Rules::Tags()) {
				const auto iconClass = PickClass(a_menu, tag, a_domain);
				Value      existing;
				if (a_table.GetMember(tag.name, &existing) && existing.IsObject()) {
					Value cls;
					existing.GetMember("cls", &cls);
					REX::INFO("{}: StarUI already has tag \"{}\" ({}); the rule files' version ({}) replaces it", a_menu.name, tag.name, Str(cls),
						iconClass);
				}
				Value def;
				a_root->CreateObject(&def);
				if (!def.IsObject()) {
					REX::WARN("{}: could not create an object for tag \"{}\"", a_menu.name, tag.name);
					continue;
				}
				def.SetMember("cls", Value(iconClass.c_str()));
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

		// ------------------------------------------------------------------ icon libraries
		// StarUI loads "StarUI Inventory Icons.swf" into a domain of its own and adds the loaded root clip
		// to the menu. FormTags.getIconByTag looks icon classes up in that domain, so the plugin finds
		// that clip (the topmost display object from another SWF whose domain has StarUI's icon base
		// class) and loads its own icon libraries into the same domain.
		std::string LoaderUrl(Value& a_object)
		{
			Value info, url;
			if (!a_object.GetMember("loaderInfo", &info) || !info.IsObject() || !info.GetMember("url", &url)) {
				return {};
			}
			return Str(url);
		}

		bool DomainOf(Value& a_object, Value* a_domain)
		{
			Value info;
			return a_object.GetMember("loaderInfo", &info) && info.IsObject() && info.GetMember("applicationDomain", a_domain) &&
			       a_domain->IsObject();
		}

		struct LibrarySearch
		{
			std::string               rootUrl;
			std::optional<ListRef>    found;
			std::string               url;
			std::int32_t              budget{ 3000 };
		};

		void WalkForLibrary(Value& a_object, const std::string& a_path, std::vector<std::int32_t>& a_indices, std::uint32_t a_depth,
			LibrarySearch& a_search)
		{
			if (a_search.found || --a_search.budget < 0 || a_depth >= 10) {
				return;
			}
			Value count;
			if (!a_object.GetMember("numChildren", &count)) {
				return;
			}
			const auto n = UInt(count).value_or(0);
			// This level's children first, then theirs: the library is usually near the top (StarUI HUD
			// adds it right under the HUD's root, after a great many of the HUD's own objects).
			std::vector<std::pair<Value, std::string>> children;
			for (std::uint32_t i = 0; i < n && i < 512 && !a_search.found; ++i) {
				Value       child;
				const Value index(static_cast<std::int32_t>(i));
				if (!a_object.Invoke("getChildAt", &child, &index, 1) || !child.IsDisplayObject()) {
					children.emplace_back();
					continue;
				}
				Value name;
				child.GetMember("name", &name);
				const auto path = a_path + "." + Str(name);
				const auto url = LoaderUrl(child);
				Value      domain;
				// Objects of the menu's own SWF are skipped by their URL when the URLs tell them apart.
				const bool other = a_search.rootUrl.empty() || url != a_search.rootUrl;
				if (other && DomainOf(child, &domain) && HasDefinition(&domain, kIconBase)) {
					a_indices.push_back(static_cast<std::int32_t>(i));
					a_search.found = ListRef{ path, a_indices, false };
					a_search.url = url;
					a_indices.pop_back();
					return;
				}
				children.emplace_back(child, path);
			}
			for (std::size_t i = 0; i < children.size() && !a_search.found; ++i) {
				auto& [child, path] = children[i];
				if (!child.IsDisplayObject()) {
					continue;
				}
				a_indices.push_back(static_cast<std::int32_t>(i));
				WalkForLibrary(child, path, a_indices, a_depth + 1, a_search);
				a_indices.pop_back();
			}
		}

		bool Resolve(Root* a_root, const ListRef& a_ref, Value* a_list);

		void FindLibrary(Root* a_root, MenuState& a_menu)
		{
			Value stage;
			if (!a_root->GetVariable(&stage, "root") || !stage.IsObject()) {
				return;
			}
			LibrarySearch             search;
			std::vector<std::int32_t> indices;
			search.rootUrl = LoaderUrl(stage);
			WalkForLibrary(stage, "root", indices, 0, search);
			if (!search.found) {
				if (a_menu.librarySearches >= 5) {
					REX::WARN("{}: StarUI's icon library not found in the menu ({} display objects looked at); the plugin's icons can't be "
							  "loaded, so tags use their StarUI fallback classes",
						a_menu.name, 3000 - std::max(search.budget, 0));
					a_menu.icons = IconState::kReady;
				}
				return;
			}
			auto& ref = *search.found;
			Value byPath;
			ref.byPath = a_root->GetVariable(&byPath, ref.path.c_str()) && byPath.IsDisplayObject();
			a_menu.library = ref;
			REX::INFO("{}: StarUI's icon library is {} ({}, found by {})", a_menu.name, ref.path, search.url, ref.byPath ? "path" : "child indices");

			// URLs relative to the menu (Interface/) first, which is how the game loads them, then next to
			// StarUI's own library as its URL is written.
			std::string base;
			if (const auto slash = search.url.find_last_of("/\\"); slash != std::string::npos) {
				base = search.url.substr(0, slash + 1);
			}
			for (const auto& file : Rules::IconLibraries()) {
				IconLoad load;
				load.file = file;
				load.urls.push_back("StarUIInjector/" + file);
				if (!base.empty() && base + "StarUIInjector/" + file != load.urls.front()) {
					load.urls.push_back(base + "StarUIInjector/" + file);
				}
				a_menu.loads.push_back(std::move(load));
			}
			a_menu.icons = IconState::kLoading;
		}

		bool StartLoad(Root* a_root, MenuState& a_menu, Value& a_library, std::size_t a_index, Clock::time_point a_now)
		{
			auto&       load = a_menu.loads[a_index];
			const auto  loaderName = kLoaderPrefix + std::to_string(a_index);
			Value       loader;
			const Value nameValue(loaderName.c_str());
			if (!a_library.Invoke("getChildByName", &loader, &nameValue, 1) || !loader.IsDisplayObject()) {
				a_root->CreateObject(&loader, "flash.display.Loader");
				if (!loader.IsDisplayObject()) {
					REX::WARN("{}: could not create a Loader for {}", a_menu.name, load.file);
					return false;
				}
				loader.SetMember("name", nameValue);
				loader.SetMember("visible", Value(false));
				if (!a_library.Invoke("addChild", nullptr, &loader, 1)) {
					REX::WARN("{}: could not add the Loader for {} to StarUI's icon library", a_menu.name, load.file);
					return false;
				}
			}
			Value domain;
			if (!DomainOf(a_library, &domain)) {
				REX::WARN("{}: StarUI's icon library has no application domain", a_menu.name);
				return false;
			}
			const auto& url = load.urls[load.url];
			Value       request, context;
			const Value urlValue(url.c_str());
			a_root->CreateObject(&request, "flash.net.URLRequest", &urlValue, 1);
			const Value contextArgs[]{ Value(false), domain };
			a_root->CreateObject(&context, "flash.system.LoaderContext", contextArgs, 2);
			if (!request.IsObject() || !context.IsObject()) {
				REX::WARN("{}: could not create a URLRequest or LoaderContext for {}", a_menu.name, url);
				return false;
			}
			const Value loadArgs[]{ request, context };
			if (!loader.Invoke("load", nullptr, loadArgs, 2)) {
				REX::WARN("{}: Loader.load(\"{}\") failed", a_menu.name, url);
				return false;
			}
			load.started = a_now;
			if (Settings::Get().debugLog) {
				REX::INFO("{}: loading {}", a_menu.name, url);
			}
			return true;
		}

		void UpdateIconLibraries(Root* a_root, MenuState& a_menu, Clock::time_point a_now)
		{
			if (a_menu.icons == IconState::kFindLibrary) {
				if (Rules::IconLibraries().empty()) {
					a_menu.icons = IconState::kReady;
					return;
				}
				if (a_menu.librarySearches >= 5 || a_now - a_menu.lastLibrarySearch < 500ms) {
					return;
				}
				++a_menu.librarySearches;
				a_menu.lastLibrarySearch = a_now;
				FindLibrary(a_root, a_menu);
				if (a_menu.icons != IconState::kLoading) {
					return;
				}
			}

			Value library;
			if (!Resolve(a_root, a_menu.library, &library)) {
				REX::WARN("{}: StarUI's icon library is gone from {}", a_menu.name, a_menu.library.path);
				a_menu.icons = IconState::kReady;
				return;
			}
			bool pending = false;
			for (std::size_t i = 0; i < a_menu.loads.size(); ++i) {
				auto& load = a_menu.loads[i];
				if (load.done) {
					continue;
				}
				if (load.started == Clock::time_point{}) {
					if (!StartLoad(a_root, a_menu, library, i, a_now)) {
						load.done = true;
						continue;
					}
					pending = true;
					continue;
				}
				Value       loader, content;
				const auto  loaderName = kLoaderPrefix + std::to_string(i);
				const Value nameValue(loaderName.c_str());
				if (library.Invoke("getChildByName", &loader, &nameValue, 1) && loader.IsDisplayObject() && loader.GetMember("content", &content) &&
					content.IsObject()) {
					REX::INFO("{}: loaded icon library {} ({})", a_menu.name, load.file, load.urls[load.url]);
					load.done = true;
					continue;
				}
				if (a_now - load.started < 2s) {
					pending = true;
					continue;
				}
				if (load.url + 1 < load.urls.size()) {
					REX::INFO("{}: {} didn't load from {}; trying {}", a_menu.name, load.file, load.urls[load.url], load.urls[load.url + 1]);
					++load.url;
					load.started = {};
					pending = true;
					continue;
				}
				REX::WARN("{}: could not load icon library {} (tried {}); tags use their fallback classes", a_menu.name, load.file,
					load.urls.size());
				load.done = true;
			}
			if (!pending) {
				a_menu.icons = IconState::kReady;
			}
		}

		// ------------------------------------------------------------------ finding the lists
		// A Shared.AS3.BSScrollingContainer with StarUI's hook object. Native code only sees public
		// members, and the list's entries (rawEntries, entryList) are protected, so the plugin goes
		// through the public entryCount and GetDataForEntry(i), which read entryList: the entries of
		// the category on screen.
		bool IsList(const Value& a_object)
		{
			Value count, mod;
			return a_object.GetMember("entryCount", &count) && UInt(count).has_value() && a_object.GetMember("mod", &mod) && mod.IsObject();
		}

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
			if (IsList(a_object)) {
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
				Value byPath;
				ref.byPath = a_root->GetVariable(&byPath, ref.path.c_str()) && byPath.IsDisplayObject() && IsList(byPath);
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
				Value fid, name, starName, filter, parsed, tag, iconTag;
				entry.GetMember("uFormID", &fid);
				entry.GetMember(SwfPatch::kIconTagKey, &iconTag);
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
				const std::string editorID = id ? Rules::EditorID(*id) : "";
				const std::string icon = iconTag.IsString() || iconTag.IsStringW() ? " icon \"" + Str(iconTag) + "\"" : "";
				REX::INFO("  [{}] {} {} {} \"{}\"{} filter {} StarUI tag {}{}{}", i, id ? std::format("{:08X}", *id) : "no-uFormID(" + Str(fid) + ")",
					id ? Rules::Describe(*id) : "?", editorID.empty() ? "-" : editorID, Str(name), other, Str(filter),
					hasParsed ? "\"" + Str(tag) + "\"" : "<not parsed yet>", icon, rule);
				++i;
			}
		}

		// ------------------------------------------------------------------ an item's own copy of its tag
		// StarUI keeps one icon class and one color per tag (tagsToClass[tag]), so an item with an icon
		// or color of its own ([ItemIcons], [Variants], [Colors]) gets a copy of its tag, "pistol~v2" or
		// "shirt~4C8DF0" (or both, "pistol~v2~F06A50"): the same definition but for the icon and color,
		// added to the table the first time it's needed. StarUI groups and filters its sidebar by tag:
		// with its rows patched (MoviePatch::IconRows), the copy only goes to the item's rows
		// (entry[SwfPatch::kIconTagKey]) and the item keeps its tag and its sidebar group; without, the
		// copy takes the tag's place, and is a sidebar group of its own.
		std::mutex                      g_variantLock;
		std::unordered_set<std::string> g_variants;  // every copy handed out (StarUI is given pointers into it)

		std::string Text(const Value& a_value)
		{
			if (a_value.IsString()) {
				const char* s = a_value.GetString();
				return s ? s : "";
			}
			return a_value.IsStringW() ? Narrow(a_value.GetStringW()) : std::string();
		}

		double Number(const Value& a_value)
		{
			if (a_value.IsNumber()) {
				return a_value.GetNumber();
			}
			if (a_value.IsInt()) {
				return a_value.GetInt();
			}
			return a_value.IsUInt() ? a_value.GetUInt() : 0.0;
		}

		// The first of a variant's icon classes that the menu's icon libraries have.
		std::string VariantClass(Root* a_root, const Rules::Variant& a_variant)
		{
			const auto& classes = a_variant.iconClasses;
			auto*       menu = MenuFor(nullptr, a_root);
			Value       library, domain;
			if (menu && !menu->library.path.empty() && Resolve(a_root, menu->library, &library) && DomainOf(library, &domain)) {
				for (const auto& cls : classes) {
					if (HasDefinition(&domain, cls)) {
						if (&cls != &classes.front()) {
							REX::INFO("{}: variant {} (\"{}\"): no class {} in the menu; using {}", menu->name, a_variant.id, a_variant.text,
								classes.front(), cls);
						}
						return cls;
					}
				}
				REX::WARN("{}: variant {} (\"{}\"): none of its classes is in the menu", menu->name, a_variant.id, a_variant.text);
			}
			for (const auto& cls : classes) {
				if (cls.starts_with("M8r.")) {
					return cls;
				}
			}
			return classes.back();
		}

		// Whether the entry's category keeps items with icons of their own in their tags' sidebar groups
		// (Settings::keepGroups).
		bool KeepsGroups(const Value& a_entry)
		{
			Value flag;
			a_entry.GetMember("iFilterFlag", &flag);
			return Settings::Get().KeepsGroups(UInt(flag).value_or(0));
		}

		// The rows' copy of the entry's tag goes (they show its tag's icon again).
		void ClearIconTag(Value& a_entry)
		{
			if (Value own; a_entry.GetMember(SwfPatch::kIconTagKey, &own) && !own.IsUndefined()) {
				a_entry.SetMember(SwfPatch::kIconTagKey, Value());
			}
		}

		// The item's copy of a_base, in StarUI's table: with the variant's icon and color, then the color
		// rule's color. nullptr when there's nothing to change, or for a tag the table doesn't define (or
		// one that is already a copy).
		const char* MakeVariant(Root* a_root, Value& a_table, const std::string& a_base, const Rules::Variant* a_variant,
			std::optional<std::uint32_t> a_color)
		{
			if (!a_root || (!a_variant && !a_color) || a_base.empty() || a_base.find('~') != std::string::npos || !a_table.IsObject()) {
				return nullptr;
			}
			auto name = a_base;
			if (a_variant) {
				name += "~" + a_variant->id;
			}
			if (a_color) {
				name += std::format("~{:06X}", *a_color);
			}
			Value existing;
			if (!a_table.GetMember(name, &existing) || !existing.IsObject()) {
				Value original;
				if (!a_table.GetMember(a_base, &original) || !original.IsObject()) {
					return nullptr;
				}
				Value def;
				a_root->CreateObject(&def);
				if (!def.IsObject()) {
					return nullptr;
				}
				const bool newIcon = a_variant && !a_variant->iconClasses.empty();
				for (const char* key : { "cls", "filter", "sort", "color" }) {
					if (newIcon && (std::strcmp(key, "cls") == 0 || std::strcmp(key, "filter") == 0)) {
						continue;  // a filter only goes with the class it was made for
					}
					if (Value v; original.GetMember(key, &v) && !v.IsUndefined()) {
						def.SetMember(key, v);
					}
				}
				std::string cls;
				if (newIcon) {
					cls = VariantClass(a_root, *a_variant);
					def.SetMember("cls", Value(cls.c_str()));
				}
				if (a_variant && a_variant->color) {
					def.SetMember("color", Value(static_cast<std::int32_t>(*a_variant->color)));
				}
				if (a_color) {
					def.SetMember("color", Value(static_cast<std::int32_t>(*a_color)));
				}
				if (!a_table.SetMember(name, def)) {
					return nullptr;
				}
				if (Settings::Get().debugLog) {
					const auto* menu = MenuFor(nullptr, a_root);
					REX::INFO("{}: tag \"{}\" added: \"{}\"{}{}{}", menu ? menu->name : "?", name, a_base,
						a_variant ? " as \"" + a_variant->text + "\"" : std::string(), cls.empty() ? std::string() : " with " + cls,
						a_color ? std::format(" in {:06X}", *a_color) : std::string());
				}
			}
			const std::scoped_lock lock(g_variantLock);
			return g_variants.insert(name).first->c_str();
		}

		// The damage types the menu's data gives a weapon (iElementalType 0 physical, 1 electric, 2 EM,
		// 3 energy, with a value above 0), as Rules::Damage flags.
		std::uint32_t DamageOf(Value& a_entry)
		{
			Value stats, lengthValue;
			if (!a_entry.GetMember("aElementalStats", &stats) || !stats.IsArray() || !stats.GetMember("length", &lengthValue)) {
				return 0;
			}
			// A type counts when it is at least a tenth of the largest: mines and grenades carry a token
			// 1 physical beside their real damage.
			std::array<double, 32> amounts{};
			double                 largest = 0;
			const auto             length = std::min<std::uint32_t>(UInt(lengthValue).value_or(0), 16);
			for (std::uint32_t i = 0; i < length; ++i) {
				Value stat, type, value;
				if (!stats.GetMember(std::to_string(i), &stat) || !stat.IsObject()) {
					continue;
				}
				stat.GetMember("iElementalType", &type);
				stat.GetMember("fValue", &value);
				if (const auto t = UInt(type); t && *t < 32 && Number(value) > 0) {
					amounts[*t] += Number(value);
					largest = std::max(largest, amounts[*t]);
				}
			}
			std::uint32_t flags = 0;
			for (std::uint32_t t = 0; t < 32; ++t) {
				if (amounts[t] > 0 && amounts[t] >= largest * 0.1) {
					flags |= 1u << t;
				}
			}
			return flags;
		}

		// What the rules need to know about one menu entry.
		Rules::Entry EntryFor(std::uint32_t a_formID, std::string a_tag, Value& a_entry)
		{
			Rules::Entry entry{ a_formID, std::move(a_tag) };
			if (Rules::VariantCount() > 0 || Rules::NameIconCount() > 0) {
				entry.damage = DamageOf(a_entry);
			}
			if (Rules::WantsQuestItems()) {
				entry.quest = QuestItems::Contains(a_formID);
			}
			return entry;
		}

		// The [NameIcons] after the item's name in StarUI's lists: StarUI's rows show
		// entry._starUI_sName (as HTML) when it's set, else sName. Once per entry object; the game sends
		// new ones with each update.
		constexpr auto kNamedKey = "_starUIInjectorNamed";

		void AddNameIcons(Value& a_entry, const Rules::Entry& a_info)
		{
			if (!Settings::Get().nameIcons || Rules::NameIconCount() == 0 || !a_entry.IsObject()) {
				return;
			}
			if (Value named; a_entry.GetMember(kNamedKey, &named) && named.IsBoolean()) {
				return;
			}
			a_entry.SetMember(kNamedKey, Value(true));
			const auto icons = Rules::NameIcons(a_info, Settings::Get().maxNameIcons, Settings::Get().nameIconSpacing);
			if (icons.empty()) {
				return;
			}
			Value name, own;
			a_entry.GetMember("sName", &name);
			if (a_entry.GetMember("_starUI_sName", &own) && (own.IsString() || own.IsStringW())) {
				name = own;  // someone else's name for it: keep it
			}
			const auto text = Text(name) + " " + icons;
			a_entry.SetMember("_starUI_sName", Value(text.c_str()));
		}

		struct TagCounts
		{
			std::uint32_t changed{ 0 };
			std::uint32_t matched{ 0 };
			std::uint32_t unparsed{ 0 };
		};

		// Gives one entry its rule tag, its own copy of the tag ([Variants], [Colors]) and its name icons,
		// once StarUI has parsed it.
		void TagEntry(MenuState& a_menu, Root* a_root, Value& a_entry, Value& a_table, TagCounts& a_counts)
		{
			if (!a_entry.IsObject()) {
				return;
			}
			Value fid, parsed;
			a_entry.GetMember("uFormID", &fid);
			const auto id = UInt(fid);
			if (!id) {
				return;
			}
			const auto* rule = Rules::TagFor(*id);
			auto        color = Rules::ColorFor(*id);
			const bool  extras = Rules::VariantCount() > 0 || (Settings::Get().nameIcons && Rules::NameIconCount() > 0);
			if (!rule && !color && !extras) {
				return;
			}
			if (!a_entry.GetMember("_starUIParsed", &parsed) || !parsed.IsObject()) {
				if (rule || color) {
					++a_counts.matched;
					++a_counts.unparsed;  // StarUI hasn't tagged it yet; a later pass will
					if (Settings::Get().debugLog && a_menu.unparsedLogged.insert(*id).second) {
						REX::INFO("{}: {:08X} ({}) not parsed by StarUI yet", a_menu.name, *id, Rules::Describe(*id));
					}
				}
				return;
			}
			Value tag;
			parsed.GetMember("tag", &tag);
			const auto current = Text(tag);
			const auto info = EntryFor(*id, rule ? *rule : current, a_entry);
			AddNameIcons(a_entry, info);
			if (current.find('~') != std::string::npos) {
				return;  // the patched parser has given it its own copy already
			}
			const auto* variant = Rules::VariantFor(info);
			if (!color && variant && variant->damageColor) {
				color = Rules::DamageColor(info.damage);
			}
			if (variant && variant->iconClasses.empty() && !variant->color && !color) {
				variant = nullptr;  // "damage" with no color for this damage, and no icon: nothing to change
			}
			if (!rule && !color && !variant) {
				return;
			}
			++a_counts.matched;
			std::string wanted = info.tag;
			if (const char* own = MakeVariant(a_root, a_table, wanted, variant, color)) {
				if (!a_menu.iconRows || !KeepsGroups(a_entry)) {
					wanted = own;  // the copy takes the tag's place: a sidebar group of its own
					ClearIconTag(a_entry);
				} else if (Value shown; !a_entry.GetMember(SwfPatch::kIconTagKey, &shown) || Text(shown) != own) {
					// The item keeps its tag (the rule's, else StarUI's); its rows show its copy.
					a_entry.SetMember(SwfPatch::kIconTagKey, Value(own));
					++a_counts.changed;
					if (Settings::Get().debugLog) {
						Value name;
						a_entry.GetMember("sName", &name);
						REX::INFO("{}: {:08X} ({}) \"{}\" icon \"{}\" (tag \"{}\")", a_menu.name, *id, Rules::Describe(*id), Str(name), own, wanted);
					}
				}
			}
			if (wanted.empty() || current == wanted) {
				return;
			}
			const std::string* want = nullptr;
			if (wanted.find('~') != std::string::npos) {
				const std::scoped_lock lock(g_variantLock);
				const auto             it = g_variants.find(wanted);
				if (it == g_variants.end()) {
					return;
				}
				want = &*it;
			} else if (rule) {
				want = rule;
			} else {
				return;
			}
			Value def;
			if (!a_table.GetMember(*want, &def) || !def.IsObject()) {
				if (a_menu.missingTags.insert(*want).second) {
					REX::WARN("{}: no tag \"{}\" in StarUI's table or the rule files ({})", a_menu.name, *want, Rules::Describe(*id));
				}
				return;
			}
			const bool setTag = parsed.SetMember("tag", Value(want->c_str()));
			const bool setDef = parsed.SetMember("tagDef", def);
			++a_counts.changed;
			if (Settings::Get().debugLog) {
				Value after, name;
				parsed.GetMember("tag", &after);
				a_entry.GetMember("sName", &name);
				REX::INFO("{}: {:08X} ({}) \"{}\" tag {} -> \"{}\" (write tag {}, tagDef {}; reads back \"{}\")", a_menu.name, *id,
					Rules::Describe(*id), Str(name), "\"" + Str(tag) + "\"", *want, setTag ? "ok" : "FAILED",
					setDef ? "ok" : "FAILED", Str(after));
			}
		}

		// ------------------------------------------------------------------ StarUI's parser asks the plugin
		// For a StarUI whose parser has been patched to ask first: ItemParserFormId.parseItemEntries
		// calls tagsToClass[kParserKey](entry.uFormID) right after creating an entry's ParsedItem, and
		// with a tag back it skips its own branches. The plugin puts a native function there that
		// answers with the item's rule tag (nothing for items without one). An unpatched StarUI never
		// reads the key.
		constexpr auto kParserKey = SwfPatch::kAskKey;

		void ParserAsks(const RE::Scaleform::GFx::FunctionHandler::Params& a_params)
		{
			if (!a_params.ret || a_params.argCount < 1 || !a_params.args) {
				return;
			}
			auto* root = a_params.movie ? a_params.movie->asMovieRoot.get() : nullptr;
			auto* menu = MenuFor(a_params.movie, root);
			if (menu && IsHud(*menu) && !Settings::Get().hudLootList) {
				return;  // turned off since: StarUI's own tags
			}
			if (menu && !menu->parserLogged) {
				menu->parserLogged = true;
				REX::INFO("{}: StarUI's parser asks the plugin for tags (patched StarUI{})", menu->name, IsHud(*menu) ? " HUD" : "");
			}
			const auto id = UInt(a_params.args[0]);
			if (!id) {
				return;
			}
			if (const auto* tag = Rules::TagFor(*id)) {
				*a_params.ret = Value(tag->c_str());  // the rules' strings live as long as the plugin
			}
		}

		class ParserFunction : public RE::Scaleform::GFx::FunctionHandler
		{
		public:
			void Call(const Params& a_params) override { ParserAsks(a_params); }
		};

		ParserFunction* ParserHandler()
		{
			// Never released: StarUI's tag table keeps a reference to it.
			static auto* function = new ParserFunction();
			return function;
		}

		// The patched parser also calls tagsToClass[kFinishKey](entry.uFormID, parsed.tag, tagsToClass,
		// entry) just before it looks up the definition of the entry's tag, whoever chose it, for every
		// entry. The plugin answers with the item's own copy of the tag when an [ItemIcons], [Variants]
		// or [Colors] rule gives it an icon or color of its own (nothing otherwise), and adds the item's
		// [NameIcons] to the entry. The parser puts the answer in entry[SwfPatch::kIconTagKey], where
		// the patched rows find it, and the item keeps its tag; in a movie without the rows patched, it
		// takes the tag's place.
		constexpr auto kFinishKey = SwfPatch::kFinishKey;

		void ParserFinishes(const RE::Scaleform::GFx::FunctionHandler::Params& a_params)
		{
			if (!a_params.ret || a_params.argCount < 4 || !a_params.args) {
				return;
			}
			const auto id = UInt(a_params.args[0]);
			if (!id) {
				return;
			}
			auto*       root = a_params.movie ? a_params.movie->asMovieRoot.get() : nullptr;
			const auto* menu = MenuFor(a_params.movie, root);
			if (menu && IsHud(*menu) && !Settings::Get().hudLootList) {
				return;
			}
			auto&      entry = a_params.args[3];
			const auto info = EntryFor(*id, Text(a_params.args[1]), entry);
			AddNameIcons(entry, info);
			const auto* variant = Rules::VariantFor(info);
			auto        color = Rules::ColorFor(*id);
			if (!color && variant && variant->damageColor) {
				color = Rules::DamageColor(info.damage);  // the [Colors] rules' color first
			}
			if (variant && variant->iconClasses.empty() && !variant->color && !color) {
				variant = nullptr;
			}
			const char* own = MakeVariant(root, a_params.args[2], info.tag, variant, color);
			if (!own) {
				return;
			}
			// With StarUI's rows patched the answer goes to the rows, and the item keeps its tag; in a
			// category set to give such items groups of their own, the copy takes the tag's place
			// (parsed, the fifth argument) and the rows show the tag's icon.
			if (menu && menu->iconRows && !IsHud(*menu) && a_params.argCount >= 5 && a_params.args[4].IsObject() && !KeepsGroups(entry)) {
				a_params.args[4].SetMember("tag", Value(own));
				return;
			}
			*a_params.ret = Value(own);
		}

		class FinishFunction : public RE::Scaleform::GFx::FunctionHandler
		{
		public:
			void Call(const Params& a_params) override { ParserFinishes(a_params); }
		};

		FinishFunction* FinishHandler()
		{
			static auto* function = new FinishFunction();  // never released, like ParserHandler's
			return function;
		}

		// StarUI HUD's views of a single item, the tag label under the crosshair and the item card, call
		// tagsToClass[kItemKey](data, parsed, tagsToClass) before they draw its icon (SwfPatch.h): data
		// is the game's item data (a loot list entry for the card of a container's item, with its
		// uFormID; the crosshair's, without one), parsed StarUI's ParsedItem from its name. The plugin
		// answers with the icon tag the item's row would show in StarUI's lists: its own copy of its
		// tag ([ItemIcons], [Variants], [Colors]), else its rule tag, else nothing (StarUI's icon).
		// StarUI's ParsedItem keeps its tag, which StarUI HUD reads for other things ("junk", "mine").
		constexpr auto kItemKey = SwfPatch::kItemKey;

		void ItemAsks(const RE::Scaleform::GFx::FunctionHandler::Params& a_params)
		{
			if (!a_params.ret || a_params.argCount < 3 || !a_params.args || !a_params.args[0].IsObject()) {
				return;
			}
			auto* root = a_params.movie ? a_params.movie->asMovieRoot.get() : nullptr;
			auto* menu = MenuFor(a_params.movie, root);
			if (!menu || !root || (IsHud(*menu) && !Settings::Get().hudCrosshair)) {
				return;
			}
			if (!menu->itemLogged) {
				menu->itemLogged = true;
				REX::INFO("{}: StarUI HUD's item under the crosshair asks the plugin for its icon (patched StarUI HUD)", menu->name);
			}
			auto& data = a_params.args[0];
			Value starTag, shown, fid;
			if (a_params.args[1].IsObject()) {
				a_params.args[1].GetMember("tag", &starTag);
			}
			data.GetMember("sName", &shown);
			const auto current = Text(starTag);
			const auto name = Text(shown);
			std::optional<std::uint32_t> id;
			const char*                  from = "its data";
			if (data.GetMember("uFormID", &fid)) {
				id = UInt(fid);
			}
			if (!id || !*id) {
				id = Crosshair::ItemFormID(name);
				from = "the crosshair";
			}
			if (!id || !*id) {
				if (Settings::Get().debugLog && menu->itemsLogged.insert(0).second) {
					REX::INFO("{}: \"{}\" under the crosshair: no item of that name there (StarUI's icon, \"{}\")", menu->name, name, current);
				}
				return;
			}
			const auto* rule = Rules::TagFor(*id);
			const auto  base = rule ? *rule : current;
			const char* answer = nullptr;
			if (!base.empty() && base.find('~') == std::string::npos) {
				const auto  info = EntryFor(*id, base, data);
				const auto* variant = Rules::VariantFor(info);
				auto        color = Rules::ColorFor(*id);
				if (!color && variant && variant->damageColor) {
					color = Rules::DamageColor(info.damage);
				}
				if (variant && variant->iconClasses.empty() && !variant->color && !color) {
					variant = nullptr;
				}
				answer = MakeVariant(root, a_params.args[2], info.tag, variant, color);
				if (Value def; !answer && rule && *rule != current && a_params.args[2].GetMember(rule->c_str(), &def) && def.IsObject()) {
					answer = rule->c_str();  // the rules' strings live as long as the plugin
				}
			}
			if (Settings::Get().debugLog && menu->itemsLogged.insert(*id).second) {
				REX::INFO("{}: {:08X} ({}) \"{}\" (from {}): {}", menu->name, *id, Rules::Describe(*id), name, from,
					answer ? std::format("icon \"{}\" (StarUI's tag \"{}\")", answer, current) : std::format("StarUI's icon, \"{}\"", current));
			}
			if (answer) {
				*a_params.ret = Value(answer);
			}
		}

		class ItemFunction : public RE::Scaleform::GFx::FunctionHandler
		{
		public:
			void Call(const Params& a_params) override { ItemAsks(a_params); }
		};

		ItemFunction* ItemHandler()
		{
			static auto* function = new ItemFunction();  // never released, like ParserHandler's
			return function;
		}

		void AnswerParser(Root* a_root, MenuState& a_menu, Value& a_table)
		{
			if (IsHud(a_menu)) {
				Value item;
				a_root->CreateFunction(&item, ItemHandler(), nullptr);
				if (!a_table.SetMember(kItemKey, item)) {
					REX::WARN("{}: could not put the plugin's function for the item under the crosshair in StarUI's tag table", a_menu.name);
				}
			}
			Value function;
			a_root->CreateFunction(&function, ParserHandler(), nullptr);
			if (!a_table.SetMember(kParserKey, function)) {
				REX::WARN("{}: could not put the plugin's function in StarUI's tag table", a_menu.name);
			} else if (Settings::Get().debugLog) {
				REX::INFO("{}: the plugin answers StarUI's parser (if StarUI is patched to ask)", a_menu.name);
			}
			if (Rules::ColorCount() == 0 && Rules::VariantCount() == 0 && (!Settings::Get().nameIcons || Rules::NameIconCount() == 0) &&
				!Settings::Get().colorPicker) {
				return;  // nothing for it to do (a color picked later needs it)
			}
			Value finish;
			a_root->CreateFunction(&finish, FinishHandler(), nullptr);
			if (!a_table.SetMember(kFinishKey, finish)) {
				REX::WARN("{}: could not put the plugin's second function in StarUI's tag table", a_menu.name);
			}
		}

		// ------------------------------------------------------------------ the menus' data updates
		// A menu gets its items through Shared.AS3.Data.BSUIDataManager.Subscribe(name, handler): on each
		// update the menu's handler hands the list the new entries (InitializeEntries), StarUI tags them
		// and the list draws, all at once. The plugin subscribes a native function to the same data after
		// the menu has; the data's listeners run in the order they were added, so the plugin's runs right
		// after the menu's, in the same dispatch, before the frame is shown: it sets the rule tags and has
		// the list update itself, and StarUI's own icons never reach the screen.
		//
		// (StarUI's list events, mod.onListInitializeEntries and mod.onListUpdate, can't be wrapped from
		// a native plugin: they hold StarUI's private methods as closures, and a native plugin can't call
		// a closure through CommonLibSF's GFx Value.)

		// The arrays the menus hand their item list (InitializeEntries(data.aItems)); the menus keep the
		// data objects in these public members, so every entry can be tagged, not just the ones shown.
		constexpr std::array kDataObjects{ "PlayerInventoryData", "ContainerInventoryData", "ShipInventoryData", "VendorInventoryData" };

		// The BSUIDataManager data each menu takes its items from.
		std::vector<const char*> DataNames(const MenuState& a_menu)
		{
			const std::string_view name = a_menu.name;
			if (name == "InventoryMenu") {
				return { "PlayerInventoryData" };
			}
			if (name == "ContainerMenu") {
				return { "PlayerContainerInventoryData", "PlayerShipContainerInventoryData", "ContainerInventoryData" };
			}
			return { "PlayerContainerInventoryData", "ContainerInventoryData", "ShipInventoryData", "BuyBackContainerInventoryData" };
		}

		// Calls a_fn(entry) for every entry of the list's menu: the menu's data arrays (the list's parent
		// keeps them), then the entries the list shows. Returns how many it looked at.
		template <class Fn>
		std::size_t ForEachEntry(Value& a_list, Fn&& a_fn)
		{
			std::size_t seen = 0;
			Value       parent;
			if (a_list.GetMember("parent", &parent) && parent.IsObject()) {
				for (const auto* name : kDataObjects) {
					Value data, items;
					if (!parent.GetMember(name, &data) || !data.IsObject() || !data.GetMember("aItems", &items) || !items.IsArray()) {
						continue;
					}
					// Elements through GetMember("0"), ("1"), ...: calls already in use, rather than
					// VisitElements, whose address this plugin hasn't needed before.
					Value lengthValue;
					items.GetMember("length", &lengthValue);
					const auto length = std::min<std::uint32_t>(UInt(lengthValue).value_or(0), 20000);
					for (std::uint32_t i = 0; i < length; ++i) {
						Value entry;
						if (!items.GetMember(std::to_string(i), &entry)) {
							break;
						}
						++seen;
						a_fn(entry);
					}
				}
			}
			Value countValue;
			if (a_list.GetMember("entryCount", &countValue)) {
				const auto n = UInt(countValue).value_or(0);
				for (std::uint32_t i = 0; i < n; ++i) {
					const Value index(static_cast<std::int32_t>(i));
					Value       entry;
					if (a_list.Invoke("GetDataForEntry", &entry, &index, 1)) {
						++seen;
						a_fn(entry);
					}
				}
			}
			return seen;
		}

		// Tags the menu's items: every entry in the menu's data arrays and the entries the list shows.
		std::uint32_t TagList(MenuState& a_menu, Root* a_root, Value& a_list, const char* a_when)
		{
			Value formTags, table;
			if (!TagTable(a_root, a_menu, &formTags, &table, nullptr)) {
				return 0;
			}
			TagCounts   counts;
			const auto  seen = ForEachEntry(a_list, [&](Value& a_entry) { TagEntry(a_menu, a_root, a_entry, table, counts); });
			if (counts.changed) {
				REX::INFO("{}: tagged {} entries {} ({} looked at, {} with rules)", a_menu.name, counts.changed, a_when, seen, counts.matched);
			}
			return counts.changed;
		}

		void DataUpdated(const RE::Scaleform::GFx::FunctionHandler::Params& a_params)
		{
			auto* root = a_params.movie ? a_params.movie->asMovieRoot.get() : nullptr;
			auto* menu = MenuFor(a_params.movie, root);
			if (!menu || !root || !menu->tagsAdded) {
				return;
			}
			if (!menu->dataLogged) {
				menu->dataLogged = true;
				REX::INFO("{}: the menu's data updates reach the plugin", menu->name);
			}
			const bool anyItems = std::ranges::any_of(menu->lists, [](const ListRef& a_ref) { return a_ref.items; });
			for (const auto& ref : menu->lists) {
				if (anyItems && !ref.items) {
					continue;  // a list of categories or mods
				}
				Value list;
				if (!Resolve(root, ref, &list)) {
					continue;
				}
				if (TagList(*menu, root, list, "right after the menu's data update") > 0) {
					list.Invoke("UpdateContainerRect");
				}
			}
		}

		class DataFunction : public RE::Scaleform::GFx::FunctionHandler
		{
		public:
			void Call(const Params& a_params) override { DataUpdated(a_params); }
		};

		DataFunction* DataHandler()
		{
			// Never released: the menus' data keeps references to it.
			static auto* function = new DataFunction();
			return function;
		}

		void Subscribe(Root* a_root, MenuState& a_menu)
		{
			a_menu.subscribed = true;
			Value manager;
			if (!a_root->GetVariable(&manager, kDataManager) || !manager.IsObject()) {
				REX::WARN("{}: no {}; tags are set after StarUI draws instead", a_menu.name, kDataManager);
				return;
			}
			Value function;
			a_root->CreateFunction(&function, DataHandler(), nullptr);
			for (const auto* name : DataNames(a_menu)) {
				const Value args[]{ Value(name), function };
				Value       result;
				if (manager.Invoke("Subscribe", &result, args, 2)) {
					REX::INFO("{}: following the menu's data \"{}\"", a_menu.name, name);
				} else {
					REX::WARN("{}: could not subscribe to the menu's data \"{}\"", a_menu.name, name);
				}
			}
		}

		// Redraws the rows on screen the way the list does (its UpdateEntryClip, which is protected): the
		// row's SetEntryText, StarUI's hook, and for StarUI's column rows (CList.UpdateEntryClip) the row's
		// colsExtension.updateColumns(data), whose callback (InvItemColed.updateCols) draws the tag icon.
		void Redraw(MenuState& a_menu, const ListRef& a_ref, Value& a_list)
		{
			Value mod, clips;
			if (!a_list.GetMember("mod", &mod) || !mod.IsObject()) {
				REX::WARN("{}: {} redraw: no mod object", a_menu.name, a_ref.path);
				return;
			}
			if (!a_list.GetMember("totalEntryClips", &clips)) {
				REX::WARN("{}: {} redraw: totalEntryClips unreadable", a_menu.name, a_ref.path);
				return;
			}
			const auto    n = UInt(clips).value_or(0);
			std::uint32_t noClip = 0, noIndex = 0, noData = 0, textFailed = 0, hookFailed = 0, columns = 0, columnsFailed = 0, drawn = 0;
			for (std::uint32_t i = 0; i < n && i < 256; ++i) {
				const Value clipArgs[]{ Value(static_cast<std::int32_t>(i)), Value(false) };
				Value       clip, index, data;
				if (!a_list.Invoke("GetClipByIndex", &clip, clipArgs, 2) || !clip.IsDisplayObject()) {
					++noClip;
					continue;
				}
				if (!a_list.Invoke("GetEntryFromClipIndex", &index, clipArgs, 1) || UInt(index).value_or(0xFFFFFFFF) == 0xFFFFFFFF) {
					++noIndex;
					continue;
				}
				if (!a_list.Invoke("GetDataForEntry", &data, &index, 1) || !data.IsObject()) {
					++noData;
					continue;
				}
				if (!clip.Invoke("SetEntryText", nullptr, &data, 1)) {
					++textFailed;
				}
				const Value hookArgs[]{ clip, data };
				if (!mod.Invoke("eventEntryAfterSetEntryText", nullptr, hookArgs, 2)) {
					++hookFailed;
				}
				Value extension;
				if (clip.GetMember("colsExtension", &extension) && extension.IsObject()) {
					if (extension.Invoke("updateColumns", nullptr, &data, 1)) {
						++columns;
					} else {
						++columnsFailed;
					}
				}
				++drawn;
			}
			if (Settings::Get().debugLog) {
				REX::INFO("{}: {} redraw: {} row clips, {} redrawn ({} with columns); no clip {}, no index {}, no data {}, SetEntryText failed {}, StarUI hook failed {}, updateColumns failed {}",
					a_menu.name, a_ref.path, n, drawn, columns, noClip, noIndex, noData, textFailed, hookFailed, columnsFailed);
			}
		}

		// Sets the rule tags on the entries of one list. a_getTable gives StarUI's tag table (fetched
		// only when a pass is needed). Returns how many entries changed.
		template <class GetTable>
		std::uint32_t Retag(MenuState& a_menu, Root* a_root, Value& a_list, GetTable&& a_getTable, ListRef& a_ref, Clock::time_point a_now)
		{
			Value countValue;
			if (!a_list.GetMember("entryCount", &countValue)) {
				return 0;
			}
			const auto count = UInt(countValue).value_or(0);
			// A pass when the list shows other entries (another category, items added or removed),
			// and every half second for entries changed in place.
			if (count == a_ref.lastCount && !a_ref.retry && a_now - a_ref.lastPass < 500ms) {
				return 0;
			}
			Value* table = a_getTable();
			if (!table) {
				return 0;
			}
			if (count != a_ref.lastCount) {
				a_ref.countChanged = a_now;
			}
			a_ref.lastCount = count;
			a_ref.lastPass = a_now;

			std::vector<Value> entries;
			entries.reserve(count);
			for (std::uint32_t i = 0; i < count; ++i) {
				const Value index(static_cast<std::int32_t>(i));
				Value       entry;
				if (a_list.Invoke("GetDataForEntry", &entry, &index, 1)) {
					entries.push_back(entry);
				}
			}

			if (!a_ref.items) {
				for (auto& entry : entries) {
					Value fid;
					if (entry.IsObject() && entry.GetMember("uFormID", &fid) && UInt(fid)) {
						a_ref.items = true;
						break;
					}
				}
			}

			// Probe each list the first time it shows items (lists are empty while the menu sets up).
			if (Settings::Get().probeLog && !entries.empty() && !a_menu.probed.contains(a_ref.path)) {
				Value fid;
				if (entries.front().IsObject() && entries.front().GetMember("uFormID", &fid) && UInt(fid)) {
					a_menu.probed.insert(a_ref.path);
					Probe(a_menu, a_ref, entries);
				}
			}

			TagCounts counts;
			for (auto& entry : entries) {
				TagEntry(a_menu, a_root, entry, *table, counts);
			}
			const auto changed = counts.changed, unparsed = counts.unparsed, matched = counts.matched;
			// StarUI tags new entries right away: with some not tagged yet, look again next frame for a
			// little while, then at the usual pace (a StarUI that tags nothing would otherwise cost a pass
			// every frame).
			a_ref.retry = unparsed > 0 && a_now - a_ref.countChanged < 3s;
			if (changed) {
				// The list's own full update (Update is protected; the public UpdateContainerRect
				// recomputes the list's rectangle from its border, which doesn't change, then calls it):
				// StarUI's onItemListUpdate, which rebuilds the subcategory sidebar from the entries' tags
				// and re-sorts, then every visible row through the list's UpdateEntryClip.
				if (a_list.Invoke("UpdateContainerRect")) {
					if (Settings::Get().debugLog) {
						REX::INFO("{}: {} refreshed through UpdateContainerRect", a_menu.name, a_ref.path);
					}
				} else {
					REX::WARN("{}: {} UpdateContainerRect failed; redrawing the rows only", a_menu.name, a_ref.path);
					Redraw(a_menu, a_ref, a_list);
				}
			}
			if (changed) {  // only when StarUI hands the list new entries, so it stays short
				REX::INFO("{}: {} retagged {} of {} entries ({} with rules)", a_menu.name, a_ref.path, changed, count, matched);
			}
			return changed;
		}

		// ------------------------------------------------------------------ the color picker
		// The color picker's key over an item: a 4-column grid of the item's icon in the palette's colors
		// (Settings::colorPalette, after the item's usual color in the first cell), on top of the menu. A click
		// on a color gives the item that color (Rules::SetUserColor, which saves it to UserColors.ini) and
		// retags its entries; a click anywhere else, or the key again, closes the grid. Everything is
		// built with the menu's own display classes, from here: nothing is added to StarUI's movies.
		constexpr auto   kPickerName = "StarUIInjector_ColorPicker";
		constexpr double kCellSize = 44.0;
		constexpr double kCellGap = 4.0;
		constexpr double kPanelPadding = 6.0;
		constexpr double kPickerIcon = 26.0;
		constexpr std::size_t kPickerColumns = 4;

		// Colors near StarUI's category sidebar.
		constexpr std::uint32_t kPanelColor = 0x000306;
		constexpr std::uint32_t kCellColor = 0x252B2F;
		constexpr std::uint32_t kLineColor = 0x3A4248;
		constexpr std::uint32_t kMarkColor = 0xAEB6BB;
		constexpr std::uint32_t kCurrentColor = 0xF0F4F6;

		struct PickerState
		{
			const void*                               movie{ nullptr };  // identity only
			MenuState*                                menu{ nullptr };
			std::uint32_t                             formID{ 0 };
			std::vector<std::optional<std::uint32_t>> cells;  // nullopt: the item's usual color (forget the user's)
		};

		PickerState g_picker;

		enum class PickerAction : std::uintptr_t
		{
			kChoose = 1,  // a cell: click
			kOver,        // a cell: the cursor comes in
			kOut,         // a cell: the cursor leaves
			kDismiss      // the rest of the screen: click
		};

		void Call(Value& a_object, const char* a_method, std::initializer_list<Value> a_args, Value* a_result = nullptr)
		{
			const std::vector<Value> args(a_args);
			a_object.Invoke(a_method, a_result, args.data(), args.size());
		}

		bool NewSprite(Root* a_root, Value* a_sprite, const char* a_name)
		{
			a_root->CreateObject(a_sprite, "flash.display.Sprite");
			if (!a_sprite->IsDisplayObject()) {
				return false;
			}
			a_sprite->SetMember("name", Value(a_name));
			return true;
		}

		// A filled rectangle in a_sprite's graphics.
		void Fill(Value& a_sprite, std::uint32_t a_color, double a_alpha, double a_x, double a_y, double a_width, double a_height)
		{
			Value graphics;
			if (!a_sprite.GetMember("graphics", &graphics) || !graphics.IsObject()) {
				return;
			}
			Call(graphics, "beginFill", { Value(a_color), Value(a_alpha) });
			Call(graphics, "drawRect", { Value(a_x), Value(a_y), Value(a_width), Value(a_height) });
			Call(graphics, "endFill", {});
		}

		// A rectangle's outline, a_thickness wide, inside the rectangle.
		void Outline(Value& a_sprite, std::uint32_t a_color, double a_alpha, double a_thickness, double a_x, double a_y, double a_width,
			double a_height)
		{
			Value graphics;
			if (!a_sprite.GetMember("graphics", &graphics) || !graphics.IsObject()) {
				return;
			}
			const double half = a_thickness / 2;
			Call(graphics, "lineStyle", { Value(a_thickness), Value(a_color), Value(a_alpha) });
			Call(graphics, "drawRect", { Value(a_x + half), Value(a_y + half), Value(a_width - a_thickness), Value(a_height - a_thickness) });
			Call(graphics, "lineStyle", {});
		}

		// A small circular arrow (reset) in a cell's top right corner: the cell for the item's usual color.
		void ResetMark(Value& a_cell)
		{
			Value graphics;
			if (!a_cell.GetMember("graphics", &graphics) || !graphics.IsObject()) {
				return;
			}
			const double cx = kCellSize - 7.5, cy = 7.5, r = 3.2;
			const double k = r * 1.41421356;  // a quarter circle's control point, as quadratic curves draw it
			Call(graphics, "lineStyle", { Value(1.3), Value(kMarkColor), Value(1.0) });
			Call(graphics, "moveTo", { Value(cx + r), Value(cy) });
			Call(graphics, "curveTo", { Value(cx + k * 0.7071), Value(cy + k * 0.7071), Value(cx), Value(cy + r) });
			Call(graphics, "curveTo", { Value(cx - k * 0.7071), Value(cy + k * 0.7071), Value(cx - r), Value(cy) });
			Call(graphics, "curveTo", { Value(cx - k * 0.7071), Value(cy - k * 0.7071), Value(cx), Value(cy - r) });
			Call(graphics, "lineStyle", {});
			Call(graphics, "beginFill", { Value(kMarkColor), Value(1.0) });
			Call(graphics, "moveTo", { Value(cx + 2.2), Value(cy - r) });
			Call(graphics, "lineTo", { Value(cx - 0.6), Value(cy - r - 2.3) });
			Call(graphics, "lineTo", { Value(cx - 0.6), Value(cy - r + 2.3) });
			Call(graphics, "endFill", {});
		}

		// StarUI's way of coloring an icon (Tools.makeColorTransform): white times the color.
		void Tint(Root* a_root, Value& a_object, std::uint32_t a_color)
		{
			const Value args[]{ Value(((a_color >> 16) & 0xFF) / 255.0), Value(((a_color >> 8) & 0xFF) / 255.0), Value((a_color & 0xFF) / 255.0),
				Value(1.0), Value(0.0), Value(0.0), Value(0.0), Value(0.0) };
			Value colorTransform, transform;
			a_root->CreateObject(&colorTransform, "flash.geom.ColorTransform", args, 8);
			if (colorTransform.IsObject() && a_object.GetMember("transform", &transform) && transform.IsObject()) {
				transform.SetMember("colorTransform", colorTransform);
			}
		}

		struct Box
		{
			double x{ 0 }, y{ 0 }, width{ 0 }, height{ 0 };
		};

		std::optional<Box> BoundsIn(Value& a_object, Value& a_space)
		{
			Value rect;
			if (!a_object.Invoke("getBounds", &rect, &a_space, 1) || !rect.IsObject()) {
				return std::nullopt;
			}
			Value x, y, width, height;
			rect.GetMember("x", &x);
			rect.GetMember("y", &y);
			rect.GetMember("width", &width);
			rect.GetMember("height", &height);
			return Box{ Number(x), Number(y), Number(width), Number(height) };
		}

		double NumberMember(Value& a_object, const char* a_name, double a_default)
		{
			Value value;
			if (!a_object.GetMember(a_name, &value) || !(value.IsNumber() || value.IsInt() || value.IsUInt())) {
				return a_default;
			}
			return Number(value);
		}

		// Scales an icon (already in a_cell) to fit and centers it.
		void Center(Value& a_icon, Value& a_cell)
		{
			auto box = BoundsIn(a_icon, a_cell);
			if (!box || box->width <= 0 || box->height <= 0) {
				return;
			}
			const double fit = kCellSize - 14.0;
			if (box->width > fit || box->height > fit) {
				const double scale = fit / std::max(box->width, box->height);
				a_icon.SetMember("scaleX", Value(NumberMember(a_icon, "scaleX", 1.0) * scale));
				a_icon.SetMember("scaleY", Value(NumberMember(a_icon, "scaleY", 1.0) * scale));
				box = BoundsIn(a_icon, a_cell);
				if (!box) {
					return;
				}
			}
			a_icon.SetMember("x", Value(NumberMember(a_icon, "x", 0.0) + kCellSize / 2 - (box->x + box->width / 2)));
			a_icon.SetMember("y", Value(NumberMember(a_icon, "y", 0.0) + kCellSize / 2 - (box->y + box->height / 2)));
		}

		bool Shown(Value a_object)
		{
			for (int depth = 0; depth < 32 && a_object.IsDisplayObject(); ++depth) {
				if (Value visible; a_object.GetMember("visible", &visible) && visible.IsBoolean() && !visible.GetBoolean()) {
					return false;
				}
				Value parent;
				if (!a_object.GetMember("parent", &parent)) {
					break;
				}
				a_object = parent;
			}
			return true;
		}

		struct Hovered
		{
			Value         list;
			Value         entry;
			std::uint32_t formID{ 0 };
			std::string   base;  // its tag (the one its own copy, if any, is made from)
			std::string   icon;  // the tag whose icon its rows show: its own copy, else its tag
		};

		// The item under the cursor: the selected entry (the list selects the row under the cursor) of
		// the item list under the cursor, else of the first item list shown.
		std::optional<Hovered> HoveredItem(Root* a_root, MenuState& a_menu, Value& a_rootClip)
		{
			Value  stage;
			double stageX = NumberMember(a_rootClip, "mouseX", 0.0), stageY = NumberMember(a_rootClip, "mouseY", 0.0);
			if (a_rootClip.GetMember("stage", &stage) && stage.IsObject()) {
				stageX = NumberMember(stage, "mouseX", stageX);
				stageY = NumberMember(stage, "mouseY", stageY);
			}
			const bool             anyItems = std::ranges::any_of(a_menu.lists, [](const ListRef& a_ref) { return a_ref.items; });
			std::optional<Hovered> fallback;
			for (const auto& ref : a_menu.lists) {
				Value list;
				if ((anyItems && !ref.items) || !Resolve(a_root, ref, &list) || !Shown(list)) {
					continue;
				}
				Value entry, fid, parsed, tag, own;
				if (!list.GetMember("selectedEntry", &entry) || !entry.IsObject() || !entry.GetMember("uFormID", &fid) || !UInt(fid) ||
					!entry.GetMember("_starUIParsed", &parsed) || !parsed.IsObject() || !parsed.GetMember("tag", &tag)) {
					continue;
				}
				entry.GetMember(SwfPatch::kIconTagKey, &own);
				const auto  current = Text(tag), copy = Text(own);
				Hovered     hovered{ list, entry, *UInt(fid), current.substr(0, current.find('~')), copy.empty() ? current : copy };
				const Value args[]{ Value(stageX), Value(stageY), Value(false) };
				Value       hit;
				if (list.Invoke("hitTestPoint", &hit, args, 3) && hit.IsBoolean() && hit.GetBoolean()) {
					return hovered;
				}
				if (!fallback) {
					fallback = std::move(hovered);
				}
			}
			return fallback;
		}

		// The color the item's icon has without the user's: the rule files', else its [Variants] rule's,
		// else its tag's.
		std::optional<std::uint32_t> UsualColor(std::uint32_t a_formID, const std::string& a_base, Value& a_entry, Value& a_table)
		{
			const auto  info = EntryFor(a_formID, a_base, a_entry);
			const auto* variant = Rules::VariantFor(info);
			auto        color = Rules::RuleColorFor(a_formID);
			if (!color && variant && variant->damageColor) {
				color = Rules::DamageColor(info.damage);
			}
			if (!color && variant && variant->color) {
				color = variant->color;
			}
			if (!color) {
				Value def, value;
				if (a_table.GetMember(a_base, &def) && def.IsObject() && def.GetMember("color", &value)) {
					if (const auto own = UInt(value)) {
						color = *own & 0xFFFFFF;
					}
				}
			}
			return color;
		}

		void ClosePicker(Root* a_root)
		{
			Value       rootClip, picker;
			const Value name(kPickerName);
			if (a_root && a_root->GetVariable(&rootClip, "root") && rootClip.IsObject() && rootClip.Invoke("getChildByName", &picker, &name, 1) &&
				picker.IsDisplayObject()) {
				rootClip.Invoke("removeChild", nullptr, &picker, 1);
			}
			g_picker = {};
		}

		// Back to the tag the entry's own copy was made from (base~...), with its definition, so that
		// TagEntry makes the copy again with the item's new color: the rows' copy goes, and a copy that
		// took the tag's place gives it back.
		bool ResetTag(Value& a_entry, Value& a_table)
		{
			ClearIconTag(a_entry);
			Value parsed, tag;
			if (!a_entry.GetMember("_starUIParsed", &parsed) || !parsed.IsObject() || !parsed.GetMember("tag", &tag)) {
				return false;
			}
			const auto current = Text(tag);
			const auto tilde = current.find('~');
			if (tilde == std::string::npos) {
				return true;
			}
			const auto base = current.substr(0, tilde);
			Value      def;
			if (!a_table.GetMember(base, &def) || !def.IsObject()) {
				return false;
			}
			parsed.SetMember("tag", Value(base.c_str()));
			parsed.SetMember("tagDef", def);
			return true;
		}

		// Gives every entry of one item, in the menu's lists and data, its tag again, and has the lists
		// update.
		void Recolor(MenuState& a_menu, Root* a_root, std::uint32_t a_formID)
		{
			Value formTags, table;
			if (!TagTable(a_root, a_menu, &formTags, &table)) {
				return;
			}
			const bool    anyItems = std::ranges::any_of(a_menu.lists, [](const ListRef& a_ref) { return a_ref.items; });
			std::uint32_t entries = 0, lists = 0;
			for (const auto& ref : a_menu.lists) {
				Value list;
				if ((anyItems && !ref.items) || !Resolve(a_root, ref, &list)) {
					continue;
				}
				std::uint32_t here = 0;
				ForEachEntry(list, [&](Value& a_entry) {
					Value fid;
					if (!a_entry.IsObject() || !a_entry.GetMember("uFormID", &fid) || UInt(fid) != a_formID || !ResetTag(a_entry, table)) {
						return;
					}
					TagCounts counts;
					TagEntry(a_menu, a_root, a_entry, table, counts);
					++here;
				});
				if (here) {
					entries += here;
					++lists;
					list.Invoke("UpdateContainerRect");
				}
			}
			if (Settings::Get().debugLog) {
				REX::INFO("{}: color picker: {:08X} retagged in {} entries of {} lists", a_menu.name, a_formID, entries, lists);
			}
		}

		void Choose(Root* a_root, std::size_t a_cell)
		{
			if (a_cell >= g_picker.cells.size() || !g_picker.menu) {
				ClosePicker(a_root);
				return;
			}
			const auto color = g_picker.cells[a_cell];
			const auto id = g_picker.formID;
			auto*      menu = g_picker.menu;
			ClosePicker(a_root);
			const bool saved = Rules::SetUserColor(id, color);
			REX::INFO("{}: color picker: {:08X} ({}, \"{}\") -> {}{}", menu->name, id, Rules::Describe(id), Rules::Name(id),
				color ? std::format("{:06X}", *color) : std::string("its usual color"), saved ? " (saved to UserColors.ini)" : "");
			Recolor(*menu, a_root, id);
		}

		void PickerEvent(const RE::Scaleform::GFx::FunctionHandler::Params& a_params)
		{
			auto* root = a_params.movie ? a_params.movie->asMovieRoot.get() : nullptr;
			if (!root || a_params.argCount < 1 || !a_params.args || !a_params.args[0].IsObject()) {
				return;
			}
			auto&      event = a_params.args[0];
			const auto action = static_cast<PickerAction>(reinterpret_cast<std::uintptr_t>(a_params.userData));
			Value      target;
			event.GetMember("currentTarget", &target);
			switch (action) {
			case PickerAction::kOver:
			case PickerAction::kOut:
				{
					Value       hover;
					const Value name("hover");
					if (target.IsDisplayObject() && target.Invoke("getChildByName", &hover, &name, 1) && hover.IsDisplayObject()) {
						hover.SetMember("visible", Value(action == PickerAction::kOver));
					}
					return;
				}
			case PickerAction::kDismiss:
				event.Invoke("stopPropagation");
				if (Settings::Get().debugLog && g_picker.menu) {
					REX::INFO("{}: color picker closed", g_picker.menu->name);
				}
				ClosePicker(root);
				return;
			case PickerAction::kChoose:
				{
					event.Invoke("stopPropagation");
					if (Value button; event.GetMember("buttonIdx", &button) && UInt(button).value_or(0) != 0) {
						return;  // Scaleform's clicks come from every mouse button: the left one picks
					}
					Value name;
					target.GetMember("name", &name);
					const auto  text = Text(name);
					std::size_t cell = std::numeric_limits<std::size_t>::max();
					if (text.starts_with("cell")) {
						std::from_chars(text.data() + 4, text.data() + text.size(), cell);
					}
					Choose(root, cell);
					return;
				}
			}
		}

		class PickerFunction : public RE::Scaleform::GFx::FunctionHandler
		{
		public:
			void Call(const Params& a_params) override { PickerEvent(a_params); }
		};

		PickerFunction* PickerHandler()
		{
			static auto* function = new PickerFunction();  // never released: the picker's listeners keep it
			return function;
		}

		void Listen(Root* a_root, Value& a_target, const char* a_type, PickerAction a_action)
		{
			Value function;
			a_root->CreateFunction(&function, PickerHandler(), reinterpret_cast<void*>(static_cast<std::uintptr_t>(a_action)));
			const Value args[]{ Value(a_type), function };
			a_target.Invoke("addEventListener", nullptr, args, 2);
		}

		bool OpenPicker(Root* a_root, MenuState& a_menu)
		{
			Value rootClip, formTags, table;
			if (!a_root->GetVariable(&rootClip, "root") || !rootClip.IsObject() || !TagTable(a_root, a_menu, &formTags, &table)) {
				return false;
			}
			auto hovered = HoveredItem(a_root, a_menu, rootClip);
			if (!hovered) {
				if (Settings::Get().debugLog) {
					REX::INFO("{}: color picker: no item under the cursor", a_menu.name);
				}
				return false;
			}
			ClosePicker(a_root);  // one left over from before, if any

			const auto  id = hovered->formID;
			const auto& base = hovered->base;
			const auto& palette = Settings::Get().colorPalette;
			std::vector<std::optional<std::uint32_t>> cells(palette.begin(), palette.end());
			cells.insert(cells.begin(), std::nullopt);  // the first cell: with 15 colors, a 4 x 4 grid
			const auto usual = UsualColor(id, base, hovered->entry, table);
			const auto chosen = Rules::UserColor(id);

			Value picker, blocker, panel;
			if (!NewSprite(a_root, &picker, kPickerName) || !NewSprite(a_root, &blocker, "blocker") || !NewSprite(a_root, &panel, "panel")) {
				REX::WARN("{}: color picker: could not create its sprites", a_menu.name);
				return false;
			}
			// Catches clicks anywhere else (nearly transparent: a shape with no fill isn't hit).
			Fill(blocker, 0x000000, 0.01, -4000.0, -4000.0, 12000.0, 12000.0);
			Listen(a_root, blocker, "click", PickerAction::kDismiss);
			picker.Invoke("addChild", nullptr, &blocker, 1);

			const std::size_t columns = std::min(kPickerColumns, cells.size());
			const std::size_t rows = (cells.size() + columns - 1) / columns;
			const double      width = kPanelPadding * 2 + columns * kCellSize + (columns - 1) * kCellGap;
			const double      height = kPanelPadding * 2 + rows * kCellSize + (rows - 1) * kCellGap;
			Fill(panel, kPanelColor, 0.94, 0.0, 0.0, width, height);
			Outline(panel, kLineColor, 1.0, 1.0, 0.0, 0.0, width, height);

			std::uint32_t icons = 0;
			for (std::size_t i = 0; i < cells.size(); ++i) {
				Value      cell;
				const auto name = "cell" + std::to_string(i);
				if (!NewSprite(a_root, &cell, name.c_str())) {
					continue;
				}
				cell.SetMember("x", Value(kPanelPadding + static_cast<double>(i % columns) * (kCellSize + kCellGap)));
				cell.SetMember("y", Value(kPanelPadding + static_cast<double>(i / columns) * (kCellSize + kCellGap)));
				Fill(cell, kCellColor, 1.0, 0.0, 0.0, kCellSize, kCellSize);
				cell.SetMember("buttonMode", Value(true));
				cell.SetMember("mouseChildren", Value(false));
				const auto color = cells[i] ? cells[i] : usual;
				if (!cells[i]) {
					ResetMark(cell);
				}

				Value       icon;
				const Value iconArgs[]{ Value(hovered->icon.c_str()), Value(static_cast<std::int32_t>(kPickerIcon)), Value(true) };
				if (formTags.Invoke("getIconByTag", &icon, iconArgs, 3) && icon.IsDisplayObject()) {
					if (color) {
						Tint(a_root, icon, *color);
					}
					cell.Invoke("addChild", nullptr, &icon, 1);
					Center(icon, cell);
					++icons;
				} else {
					Fill(cell, color.value_or(0xFFFFFF), 1.0, 12.0, 12.0, kCellSize - 24.0, kCellSize - 24.0);  // no icon: a swatch
				}

				Value hover;
				if (NewSprite(a_root, &hover, "hover")) {
					Fill(hover, 0xFFFFFF, 0.10, 0.0, 0.0, kCellSize, kCellSize);
					Outline(hover, kMarkColor, 0.9, 1.0, 0.0, 0.0, kCellSize, kCellSize);
					hover.SetMember("visible", Value(false));
					cell.Invoke("addChild", nullptr, &hover, 1);
				}
				if (cells[i] == chosen) {  // the user's color, or the usual one's cell when there's none
					Value current;
					if (NewSprite(a_root, &current, "current")) {
						Outline(current, kCurrentColor, 1.0, 2.0, 0.0, 0.0, kCellSize, kCellSize);
						cell.Invoke("addChild", nullptr, &current, 1);
					}
				}
				Listen(a_root, cell, "click", PickerAction::kChoose);
				Listen(a_root, cell, "rollOver", PickerAction::kOver);
				Listen(a_root, cell, "rollOut", PickerAction::kOut);
				panel.Invoke("addChild", nullptr, &cell, 1);
			}

			// Next to the cursor, inside the movie's area.
			Value      info;
			double     areaWidth = 1920.0, areaHeight = 1080.0;
			if (rootClip.GetMember("loaderInfo", &info) && info.IsObject()) {
				areaWidth = NumberMember(info, "width", areaWidth);
				areaHeight = NumberMember(info, "height", areaHeight);
			}
			const double mouseX = NumberMember(rootClip, "mouseX", areaWidth / 2), mouseY = NumberMember(rootClip, "mouseY", areaHeight / 2);
			double       x = mouseX + 18.0;
			if (x + width > areaWidth - 8.0) {
				x = mouseX - 18.0 - width;
			}
			x = std::clamp(x, 8.0, std::max(8.0, areaWidth - 8.0 - width));
			const double y = std::clamp(mouseY - height / 2, 8.0, std::max(8.0, areaHeight - 8.0 - height));
			panel.SetMember("x", Value(x));
			panel.SetMember("y", Value(y));
			picker.Invoke("addChild", nullptr, &panel, 1);
			if (!rootClip.Invoke("addChild", nullptr, &picker, 1)) {
				REX::WARN("{}: color picker: could not add it to the menu", a_menu.name);
				return false;
			}
			g_picker = { a_menu.movie, &a_menu, id, std::move(cells) };
			if (Settings::Get().debugLog) {
				REX::INFO("{}: color picker for {:08X} ({}, \"{}\", tag \"{}\", icon \"{}\"): {} cells, {} with the item's icon; usual color {}, picked {}",
					a_menu.name, id, Rules::Describe(id), Rules::Name(id), base, hovered->icon, g_picker.cells.size(), icons,
					usual ? std::format("{:06X}", *usual) : std::string("none"), chosen ? std::format("{:06X}", *chosen) : std::string("none"));
			}
			return true;
		}

		// Whether the game's window is the one in front (the key is read from the keyboard's state).
		bool GameInFront()
		{
			std::uint32_t process = 0;
			void*         window = ::W32_IMPL_GetForegroundWindow();
			if (!window) {
				return false;
			}
			::W32_IMPL_GetWindowThreadProcessId(window, &process);
			return process == ::W32_IMPL_GetCurrentProcessId();
		}

		// The picker's key, once a frame: opens the picker over the item under the cursor in the first
		// StarUI menu with one, or closes it.
		void UpdatePicker(RE::UI* a_ui, std::span<const RE::BSFixedString> a_names)
		{
			const auto& settings = Settings::Get();
			if (!settings.colorPicker) {
				return;
			}
			if (g_picker.movie && std::ranges::none_of(g_menus, [](const MenuState& a_menu) { return a_menu.movie == g_picker.movie; })) {
				g_picker = {};  // its menu closed, and the picker with it
			}
			static bool wasDown = false;
			const bool  down = (::W32_IMPL_GetAsyncKeyState(static_cast<std::int32_t>(settings.colorPickerKey)) & 0x8000) != 0;
			const bool  pressed = down && !wasDown;
			wasDown = down;
			if (!pressed || !GameInFront()) {
				return;
			}
			for (std::size_t i = 0; i < g_menus.size() && i < a_names.size(); ++i) {
				auto& menu = g_menus[i];
				if (!menu.movie || !menu.tagsAdded || IsHud(menu)) {
					continue;
				}
				const auto movie = a_ui->GetMenuMovie(a_names[i]);
				if (!movie || movie.get() != menu.movie || !movie->asMovieRoot) {
					continue;
				}
				auto* root = movie->asMovieRoot.get();
				if (g_picker.movie == menu.movie) {
					if (settings.debugLog) {
						REX::INFO("{}: color picker closed", menu.name);
					}
					ClosePicker(root);
					return;
				}
				if (OpenPicker(root, menu)) {
					return;
				}
			}
		}

		// ------------------------------------------------------------------ per menu
		void UpdateMenu(RE::UI* a_ui, MenuState& a_menu, const RE::BSFixedString& a_name)
		{
			if (!a_ui->IsMenuOpen(a_name) || (IsHud(a_menu) && !Settings::Get().hudLootList && !Settings::Get().hudCrosshair)) {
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
				auto probed = std::move(a_menu.probed);
				a_menu = MenuState{ a_menu.name };
				a_menu.probed = std::move(probed);
				a_menu.movie = movie.get();
				a_menu.movieRoot = root;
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
			}

			// The plugin's icon libraries first, so each tag can use the first of its classes that exists.
			if (a_menu.icons != IconState::kReady) {
				UpdateIconLibraries(root, a_menu, now);
				if (a_menu.icons != IconState::kReady) {
					return;
				}
			}
			if (!a_menu.tagsAdded) {
				Value formTags, table, library, domain;
				if (!TagTable(root, a_menu, &formTags, &table)) {
					return;
				}
				a_menu.tagsAdded = true;
				a_menu.iconRows = MoviePatch::IconRows(IsHud(a_menu) ? "hudrolloveractivationwidget" : Lower(a_menu.name));
				REX::INFO("{}: {}", a_menu.name, a_menu.iconRows ?
				                                     "items with icons or colors of their own keep their tags (and StarUI's sidebar groups); their rows show their own" :
				                                     "items with icons or colors of their own get a copy of their tag (StarUI's rows aren't patched), each a sidebar group of its own");
				const bool haveDomain = !a_menu.library.path.empty() && Resolve(root, a_menu.library, &library) && DomainOf(library, &domain);
				AddTags(root, a_menu, table, haveDomain ? &domain : nullptr);
				AnswerParser(root, a_menu, table);
			}
			if (IsHud(a_menu)) {
				// StarUI HUD's loot list parses its entries as it draws them, through the patched parser,
				// which asks the plugin: nothing to follow or retag here.
				return;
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

			bool anyList = false;
			for (auto& ref : a_menu.lists) {
				Value list;
				if (!Resolve(root, ref, &list)) {
					continue;
				}
				anyList = true;
				Retag(a_menu, root, list, getTable, ref, now);
			}
			if (anyList && !a_menu.subscribed) {
				Subscribe(root, a_menu);
			}
			if (!anyList) {
				a_menu.lists.clear();  // look for them again
				a_menu.searches = 0;
			}
		}
	}

	void Update()
	{
		OSF::ApplyChanges();
		auto* ui = RE::UI::GetSingleton();
		if (!ui) {
			return;
		}
		Hud::Update(ui);
		Favorites::Update(ui);
		static const RE::BSFixedString names[]{ RE::BSFixedString("InventoryMenu"), RE::BSFixedString("ContainerMenu"),
			RE::BSFixedString("BarterMenu"), RE::BSFixedString("HUDMenu") };
		for (std::size_t i = 0; i < g_menus.size(); ++i) {
			UpdateMenu(ui, g_menus[i], names[i]);
		}
		UpdatePicker(ui, names);
	}
}
