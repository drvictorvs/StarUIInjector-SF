#include "Favorites.h"

#include "IstIcons.h"
#include "QuestItems.h"
#include "Rules.h"
#include "Settings.h"

namespace SUII::Favorites
{
	namespace
	{
		using Value = RE::Scaleform::GFx::Value;
		using Root = RE::Scaleform::GFx::ASMovieRootBase;
		using Clock = std::chrono::steady_clock;

		constexpr std::size_t kSlots = 12;
		constexpr auto        kFolder = "Data/Interface/StarUIInjector/Favorites";
		constexpr auto        kUrl = "StarUIInjector/Favorites/";  // from the menu's folder, Interface
		constexpr auto        kDataManager = "Shared.AS3.Data.BSUIDataManager";
		constexpr auto        kData = "FavoritesData";
		constexpr auto        kSymbol = 2;       // ImageFixture.FT_SYMBOL: a class of a library
		constexpr auto        kGrownFrame = 3u;  // the icon clips grow to their full size over their first three frames
		constexpr auto        kGrowTime = 1s;    // don't wait longer than this for that
		constexpr auto        kLoadTime = 3s;    // an icon that isn't there by then didn't load

		struct Icon
		{
			std::string cls;
			std::string directory;
		};

		// Class -> the copy that has it, without ".swf", as the menu wants it.
		std::unordered_map<std::string, std::string> g_classes;
		std::unordered_set<std::string>              g_failed;  // copies the menu couldn't load, this session

		// No GFx values kept between frames.
		struct State
		{
			const void*                          movie{ nullptr };  // identity only
			Clock::time_point                    opened{};
			Clock::time_point                    applied{};
			bool                                 subscribed{ false };
			bool                                 pending{ false };  // the icons are to be set
			bool                                 check{ false };    // the icons set are to be checked
			std::array<std::string, kSlots>      directories;       // the slots the plugin gave an icon
			std::array<std::uint32_t, kSlots>    logged{};
		};
		State g_state;

		std::string Text(const Value& a_value)
		{
			const char* text = a_value.IsString() ? a_value.GetString() : nullptr;
			return text ? text : "";
		}

		double Number(const Value& a_value)
		{
			return a_value.IsNumber() ? a_value.GetNumber() : a_value.IsInt() ? a_value.GetInt() : a_value.IsUInt() ? a_value.GetUInt() : 0.0;
		}

		bool Member(const Value& a_object, const char* a_name, Value* a_out)
		{
			return a_object.IsObject() && a_object.GetMember(a_name, a_out);
		}

		// The base form in each favorites slot (0: none, a power, or two items that claim the slot).
		std::array<RE::TESBoundObject*, kSlots> SlotItems()
		{
			std::array<RE::TESBoundObject*, kSlots> items{};
			std::array<bool, kSlots>                twice{};
			if (auto* player = RE::PlayerCharacter::GetSingleton()) {
				player->ForEachInventoryItem([&](const RE::BGSInventoryItem& a_item) {
					if (a_item.object && a_item.unk24 >= 0 && a_item.unk24 < static_cast<std::int8_t>(kSlots)) {
						const auto slot = static_cast<std::size_t>(a_item.unk24);
						twice[slot] = twice[slot] || (items[slot] && items[slot] != a_item.object);
						items[slot] = a_item.object;
					}
					return RE::BSContainer::ForEachResult::kContinue;
				});
			}
			for (std::size_t i = 0; i < kSlots; ++i) {
				if (twice[i]) {
					items[i] = nullptr;
				}
			}
			return items;
		}

		std::optional<Icon> FirstOf(const std::vector<std::string>& a_classes)
		{
			for (const auto& cls : a_classes) {
				if (const auto it = g_classes.find(cls); it != g_classes.end() && !g_failed.contains(it->second)) {
					return Icon{ cls, it->second };
				}
			}
			return std::nullopt;
		}

		// StarUI's tag for an item by the game's icon for it, for the [Variants] lines. nullptr: not a
		// kind of item these icons are for.
		const char* StarUITag(std::string_view a_gameIcon)
		{
			constexpr std::pair<std::string_view, const char*> kTags[]{ { "Meds", "aid" }, { "Grenade", "grenade" }, { "Mine", "mine" } };
			for (const auto& [icon, tag] : kTags) {
				if (icon == a_gameIcon) {
					return tag;
				}
			}
			return nullptr;
		}

		// The rules' icon for an item: its [ItemIcons] or [Variants] line's, else its tag's.
		std::optional<Icon> IconFor(const RE::TESBoundObject& a_item, std::string_view a_gameIcon)
		{
			const auto   id = static_cast<std::uint32_t>(a_item.GetFormID());
			const auto*  tag = Rules::TagFor(id);
			const char*  known = StarUITag(a_gameIcon);
			Rules::Entry entry{ id, tag ? *tag : known ? known : "" };
			if (Rules::WantsQuestItems()) {
				entry.quest = QuestItems::Contains(id);
			}
			if (const auto* variant = Rules::VariantFor(entry)) {
				if (auto icon = FirstOf(variant->iconClasses)) {
					return icon;
				}
			}
			if (tag) {
				const auto& tags = Rules::Tags();
				if (const auto it = std::ranges::find(tags, *tag, &Rules::Tag::name); it != tags.end()) {
					return FirstOf(it->iconClasses);
				}
			}
			return std::nullopt;
		}

		// The menu, and its data's array of slots.
		bool Find(Root* a_root, Value* a_menu, Value* a_items)
		{
			Value       manager, provider, data;
			const Value args[]{ Value(kData), Value(false) };
			return a_root->GetVariable(a_menu, "root.Menu_mc") && a_menu->IsDisplayObject() && a_root->GetVariable(&manager, kDataManager) &&
			       manager.IsObject() && manager.Invoke("GetDataFromClient", &provider, args, 2) && Member(provider, "data", &data) &&
			       Member(data, "aFavoriteItems", a_items) && a_items->IsArray();
		}

		bool EntryClip(Value& a_menu, std::size_t a_slot, Value* a_clip, Value* a_icon)
		{
			const Value index(static_cast<std::uint32_t>(a_slot));
			return a_menu.Invoke("GetEntryClip", a_clip, &index, 1) && a_clip->IsDisplayObject() && Member(*a_clip, "Icon_mc", a_icon) &&
			       a_icon->IsDisplayObject();
		}

		// Whether the icon clips have reached their full size: the menu fits an icon to its clip's size
		// when it loads.
		bool Grown(Value& a_menu)
		{
			for (std::size_t i = 0; i < kSlots; ++i) {
				Value clip, icon, frame, frames;
				if (EntryClip(a_menu, i, &clip, &icon) && Member(icon, "currentFrame", &frame) && Member(icon, "totalFrames", &frames) &&
					Number(frame) < std::min<double>(kGrownFrame, Number(frames))) {
					return false;
				}
			}
			return true;
		}

		void SetIcons(Root* a_root, Value& a_menu, Value& a_items)
		{
			const auto items = SlotItems();
			for (std::size_t i = 0; i < kSlots; ++i) {
				g_state.directories[i].clear();
				Value entry, image, type, name, power;
				if (!items[i] || !a_items.GetMember(std::to_string(i), &entry) || !Member(entry, "iconImage", &image) ||
					!Member(image, "iFixtureType", &type) || Number(type) < 0 || !Member(image, "sImageName", &name) ||
					(Member(entry, "bIsPower", &power) && power.IsBoolean() && power.GetBoolean())) {
					continue;  // empty, or not an item's
				}
				const auto gameIcon = Text(name);
				const auto icon = IconFor(*items[i], gameIcon);
				if (Settings::Get().debugLog && g_state.logged[i] != items[i]->GetFormID()) {
					g_state.logged[i] = items[i]->GetFormID();
					REX::INFO("FavoritesMenu: slot {}: {:08X} \"{}\", the game's icon {} -> {}", i + 1, g_state.logged[i],
						Rules::Name(g_state.logged[i]), gameIcon, icon ? icon->cls : "kept");
				}
				Value clip, fixture;
				if (!icon || !EntryClip(a_menu, i, &clip, &fixture)) {
					continue;
				}
				Value ours, own;
				a_root->CreateObject(&ours);
				a_root->CreateObject(&own);
				if (!ours.IsObject() || !own.IsObject()) {
					return;
				}
				own.SetMember("iFixtureType", Value(static_cast<std::int32_t>(kSymbol)));
				own.SetMember("sDirectory", Value(icon->directory.c_str()));
				own.SetMember("sImageName", Value(icon->cls.c_str()));
				ours.SetMember("iconImage", own);
				ours.SetMember("bIsPower", Value(false));
				if (clip.Invoke("LoadIcon", nullptr, &ours, 1)) {
					g_state.directories[i] = icon->directory;
					g_state.check = true;
				}
			}
			g_state.applied = Clock::now();
		}

		// Sets the icons now, or once the icon clips have grown.
		void Apply(Root* a_root)
		{
			g_state.pending = true;
			if (!Settings::Get().favoritesIcons) {
				g_state.pending = false;
				return;
			}
			Value menu, items;
			if (!Find(a_root, &menu, &items) || (!Grown(menu) && Clock::now() - g_state.opened < kGrowTime)) {
				return;
			}
			g_state.pending = false;
			SetIcons(a_root, menu, items);
		}

		// Slots whose icon didn't load get the game's back.
		void Check(Root* a_root)
		{
			g_state.check = false;
			Value menu, items;
			if (!Find(a_root, &menu, &items)) {
				return;
			}
			for (std::size_t i = 0; i < kSlots; ++i) {
				Value clip, fixture, symbol, entry;
				if (g_state.directories[i].empty() || !EntryClip(menu, i, &clip, &fixture) ||
					(Member(fixture, "symbolInstance", &symbol) && symbol.IsObject())) {
					continue;
				}
				if (g_failed.insert(g_state.directories[i]).second) {
					REX::WARN("FavoritesMenu: Interface/{}.swf didn't load; its items keep the game's icons", g_state.directories[i]);
				}
				g_state.directories[i].clear();
				if (items.GetMember(std::to_string(i), &entry)) {
					clip.Invoke("LoadIcon", nullptr, &entry, 1);
				}
			}
		}

		// The menu's data changed. The menu's own listener came first and has put the game's icons back.
		class DataFunction : public RE::Scaleform::GFx::FunctionHandler
		{
		public:
			void Call(const Params& a_params) override
			{
				auto* root = a_params.movie ? a_params.movie->asMovieRoot.get() : nullptr;
				if (root && a_params.movie == g_state.movie) {
					Apply(root);
				}
			}
		};

		DataFunction* DataHandler()
		{
			static auto* function = new DataFunction();  // never released: the menu's data keeps references to it
			return function;
		}

		void Subscribe(Root* a_root)
		{
			Value manager, function;
			if (!a_root->GetVariable(&manager, kDataManager) || !manager.IsObject()) {
				return;  // not set up yet
			}
			g_state.subscribed = true;
			g_state.pending = true;
			a_root->CreateFunction(&function, DataHandler(), nullptr);
			const Value args[]{ Value(kData), function };
			Value       result;
			if (!manager.Invoke("Subscribe", &result, args, 2)) {
				REX::WARN("FavoritesMenu: could not subscribe to \"{}\"; its icons are only set when it opens", kData);
			}
		}

		std::vector<std::uint8_t> Read(const std::filesystem::path& a_path)
		{
			std::ifstream in(a_path, std::ios::binary);
			return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
		}
	}

	void Prepare()
	{
		g_classes.clear();
		if (!Settings::Get().favoritesIcons) {
			REX::INFO("Favorites menu icons off (bFavoritesIcons = 0)");
			return;
		}
		const std::filesystem::path     libraries("Data/Interface/StarUIInjector"), folder(kFolder);
		std::unordered_set<std::string> stems;
		std::error_code                 ec;
		std::filesystem::create_directories(folder, ec);
		for (const auto& file : Rules::IconLibraries()) {
			auto copy = IstIcons::MovieClips(Read(libraries / file));
			if (copy.swf.empty()) {
				REX::WARN("Favorites menu icons: {} {}", file, copy.error);
				continue;
			}
			std::string stem;  // the menu makes a URL of it: letters and digits only
			for (const char c : std::filesystem::path(file).stem().string()) {
				if (std::isalnum(static_cast<unsigned char>(c))) {
					stem.push_back(c);
				}
			}
			while (stem.empty() || !stems.insert(Lower(stem)).second) {
				stem.push_back('X');
			}
			const auto target = folder / (stem + ".swf");
			if (Read(target) != copy.swf) {
				std::ofstream out(target, std::ios::binary | std::ios::trunc);
				out.write(reinterpret_cast<const char*>(copy.swf.data()), static_cast<std::streamsize>(copy.swf.size()));
				out.close();
				if (!out) {
					REX::ERROR("Favorites menu icons: could not write {}", target.string());
					continue;
				}
			}
			for (auto& cls : copy.classes) {
				g_classes.try_emplace(std::move(cls), kUrl + stem);
			}
		}
		REX::INFO("Favorites menu icons: {} icons from {} libraries, in {}", g_classes.size(), stems.size(), folder.string());
	}

	void Update(RE::UI* a_ui)
	{
		static const RE::BSFixedString name("FavoritesMenu");
		if (g_classes.empty() || !a_ui->IsMenuOpen(name)) {
			g_state.movie = nullptr;
			return;
		}
		const auto movie = a_ui->GetMenuMovie(name);
		if (!movie || !movie->asMovieRoot) {
			return;
		}
		auto*      root = movie->asMovieRoot.get();
		const auto now = Clock::now();
		if (g_state.movie != movie.get()) {
			g_state = State{};
			g_state.movie = movie.get();
			g_state.opened = now;
		}
		if (!g_state.subscribed) {
			Subscribe(root);
		}
		if (g_state.pending) {
			Apply(root);
		} else if (g_state.check && now - g_state.applied > kLoadTime) {
			Check(root);
		}
	}
}
