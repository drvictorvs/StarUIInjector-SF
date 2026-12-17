#include "Injector.h"

#include "QuestItems.h"
#include "Rules.h"
#include "SwfPatch.h"
#include "Settings.h"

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
			std::unordered_set<std::string> probed;  // lists already probed (with item entries), once per game session
			std::unordered_set<std::string> missingTags;
		};

		std::array<MenuState, 3> g_menus{ { { "InventoryMenu" }, { "ContainerMenu" }, { "BarterMenu" } } };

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
			for (std::uint32_t i = 0; i < n && i < 512 && !a_search.found; ++i) {
				Value       child;
				const Value index(static_cast<std::int32_t>(i));
				if (!a_object.Invoke("getChildAt", &child, &index, 1) || !child.IsDisplayObject()) {
					continue;
				}
				Value name;
				child.GetMember("name", &name);
				a_indices.push_back(static_cast<std::int32_t>(i));
				const auto path = a_path + "." + Str(name);
				const auto url = LoaderUrl(child);
				Value      domain;
				// Objects of the menu's own SWF are skipped by their URL when the URLs tell them apart.
				const bool other = a_search.rootUrl.empty() || url != a_search.rootUrl;
				if (other && DomainOf(child, &domain) && HasDefinition(&domain, kIconBase)) {
					a_search.found = ListRef{ path, a_indices, false };
					a_search.url = url;
				} else {
					WalkForLibrary(child, path, a_indices, a_depth + 1, a_search);
				}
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
				const std::string editorID = id ? Rules::EditorID(*id) : "";
				REX::INFO("  [{}] {} {} {} \"{}\"{} filter {} StarUI tag {}{}", i, id ? std::format("{:08X}", *id) : "no-uFormID(" + Str(fid) + ")",
					id ? Rules::Describe(*id) : "?", editorID.empty() ? "-" : editorID, Str(name), other, Str(filter),
					hasParsed ? "\"" + Str(tag) + "\"" : "<not parsed yet>", rule);
				++i;
			}
		}

		// ------------------------------------------------------------------ an item's own copy of its tag
		// StarUI keeps one icon class and one color per tag (tagsToClass[tag]), so an item with an icon
		// or color of its own ([Variants], [Colors]) gets a copy of its tag, "pistol~v2" or
		// "shirt~4C8DF0" (or both, "pistol~v2~F06A50"): the same definition but for the icon and color,
		// added to the table the first time it's needed. StarUI also groups the sidebar by tag, so each
		// copy is a group of its own.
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
				wanted = own;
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
			if (auto* menu = MenuFor(a_params.movie, root); menu && !menu->parserLogged) {
				menu->parserLogged = true;
				REX::INFO("{}: StarUI's parser asks the plugin for tags (patched StarUI)", menu->name);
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
		// entry. The plugin answers with the item's own copy of the tag when a [Variants] or [Colors]
		// rule gives it an icon or color of its own (nothing otherwise, and the parser keeps the tag),
		// and adds the item's [NameIcons] to the entry.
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
			auto*      root = a_params.movie ? a_params.movie->asMovieRoot.get() : nullptr;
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
			if (const char* own = MakeVariant(root, a_params.args[2], info.tag, variant, color)) {
				*a_params.ret = Value(own);
			}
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

		void AnswerParser(Root* a_root, MenuState& a_menu, Value& a_table)
		{
			Value function;
			a_root->CreateFunction(&function, ParserHandler(), nullptr);
			if (!a_table.SetMember(kParserKey, function)) {
				REX::WARN("{}: could not put the plugin's function in StarUI's tag table", a_menu.name);
			} else if (Settings::Get().debugLog) {
				REX::INFO("{}: the plugin answers StarUI's parser (if StarUI is patched to ask)", a_menu.name);
			}
			if (Rules::ColorCount() == 0 && Rules::VariantCount() == 0 && (!Settings::Get().nameIcons || Rules::NameIconCount() == 0)) {
				return;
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

		// Tags the menu's items: every entry in the menu's data arrays and the entries the list shows.
		std::uint32_t TagList(MenuState& a_menu, Root* a_root, Value& a_list, const char* a_when)
		{
			Value formTags, table;
			if (!TagTable(a_root, a_menu, &formTags, &table, nullptr)) {
				return 0;
			}
			TagCounts   counts;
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
						TagEntry(a_menu, a_root, entry, table, counts);
					}
				}
			}
			Value countValue;
			if (a_list.GetMember("entryCount", &countValue)) {
				const auto n = UInt(countValue).value_or(0);
				seen += n;
				for (std::uint32_t i = 0; i < n; ++i) {
					const Value index(static_cast<std::int32_t>(i));
					Value       entry;
					if (a_list.Invoke("GetDataForEntry", &entry, &index, 1)) {
						TagEntry(a_menu, a_root, entry, table, counts);
					}
				}
			}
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
				const bool haveDomain = !a_menu.library.path.empty() && Resolve(root, a_menu.library, &library) && DomainOf(library, &domain);
				AddTags(root, a_menu, table, haveDomain ? &domain : nullptr);
				AnswerParser(root, a_menu, table);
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
