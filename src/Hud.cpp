#include "Hud.h"

#include "AddressCheck.h"
#include "Rules.h"
#include "Settings.h"

#include <atomic>
#include <cmath>
#include <ranges>

namespace SUII::Hud
{
	namespace
	{
		using Value = RE::Scaleform::GFx::Value;
		using Root = RE::Scaleform::GFx::ASMovieRootBase;
		using Clock = std::chrono::steady_clock;
		std::atomic_bool g_ready{ false };

		// Never hold GFx values or a reference to a picked object across menu advances.
		struct State
		{
			Root* root{};
			std::vector<int> path;
			Clock::time_point nextSearch{};
			std::uint32_t form{};
			std::string icon;
			std::string displayed;
			bool warned{};
			Clock::time_point pending{};
			bool retried{};
			bool positioned{};
			double width{}, height{}, x{}, y{}, sx{}, sy{};
			std::string_view anchor;
			int labelIndex{ -1 };
			bool reported{};
			std::array<double, 4> tint{ -1, -1, -1, -1 };  // the last one set, for this icon and label
			std::unordered_set<std::string> filtered;      // the icons that have a label's shadow
		};
		State g_state;

		std::string_view Signature(RE::FormType a_type)
		{
			switch (a_type) {
			case RE::FormType::kACTI: return "acti";
			case RE::FormType::kFURN: return "furn";
			case RE::FormType::kTERM: return "term";
			case RE::FormType::kDOOR: return "door";
			case RE::FormType::kCONT: return "cont";
			default: return {};
			}
		}

		void Pick()
		{
			auto* player = RE::PlayerCharacter::GetSingleton();
			auto* ref = player ? player->crosshairRef : nullptr;
			if (ref) {
				const auto base = ref->GetBaseObject();
				if (base) {
					const auto id = static_cast<std::uint32_t>(base->GetFormID());
					if (id == g_state.form) {
						return;
					}
					if (const auto type = Signature(base->GetFormType()); !type.empty()) {
						g_state.form = id;
						g_state.reported = false;
						const auto* editor = base->GetFormEditorID();
						g_state.icon = Rules::HudIcon(id, type, editor ? editor : "");
						if (Settings::Get().debugLog) {
							REX::INFO("HUD: {} {:08X} {} -> {}", type, id, editor ? editor : "", g_state.icon);
						}
						return;
					}
				}
			}
			g_state.form = 0;
			g_state.icon.clear();
		}

		double Number(const Value& a_obj, const char* a_prop)
		{
			Value v;
			if (a_obj.GetMember(a_prop, &v)) {
				if (v.IsInt()) return v.GetInt();
				if (v.IsUInt()) return v.GetUInt();
				if (v.IsNumber() && std::isfinite(v.GetNumber())) return v.GetNumber();
			}
			return 0;
		}

		bool Child(Value& a_parent, int a_index, Value& a_out)
		{
			const Value index(a_index);
			return a_index < Number(a_parent, "numChildren") &&
			       a_parent.Invoke("getChildAt", &a_out, &index, 1) && a_out.IsDisplayObject();
		}

		// The vanilla header remains in the display list even when StarUI hides it.
		// Use it to find the activation widget, not to decide which label is drawn.
		bool ActivationWidget(Value& a_header, Value& a_clip)
		{
			Value name, text, field;
			return a_header.GetMember("Name_mc", &name) && name.IsDisplayObject() &&
			       name.GetMember("Text_mc", &text) && text.IsDisplayObject() &&
			       text.GetMember("Text_tf", &field) && field.IsDisplayObject() &&
			       a_header.GetMember("parent", &a_clip) && a_clip.IsDisplayObject();
		}

		bool Find(Value& a_node, Value& a_clip, int& a_budget)
		{
			if (--a_budget < 0 || g_state.path.size() >= 24) return false;
			Value name;
			if (a_node.GetMember("name", &name) && name.IsString() &&
				std::string_view(name.GetString()) == "Header_mc" && ActivationWidget(a_node, a_clip)) {
				return true;
			}
			const auto count = Number(a_node, "numChildren");
			for (int i = 0; i < count && i < 512 && a_budget > 0; ++i) {
				Value child;
				if (!Child(a_node, i, child)) continue;
				g_state.path.push_back(i);
				if (Find(child, a_clip, a_budget)) return true;
				g_state.path.pop_back();
			}
			return false;
		}

		bool Resolve(Root* a_root, Value& a_clip)
		{
			Value root;
			if (!a_root->GetVariable(&root, "root") || !root.IsDisplayObject()) return false;
			if (!g_state.path.empty()) {
				Value node = root;
				bool valid = true;
				for (int i : g_state.path) {
					Value child;
					if (!Child(node, i, child)) {
						valid = false;
						break;
					}
					node = child;
				}
				if (valid && ActivationWidget(node, a_clip)) return true;
				g_state.positioned = false;
				g_state.path.clear();
				g_state.nextSearch = {};
			}
			const auto now = Clock::now();
			if (now < g_state.nextSearch) return false;
			g_state.nextSearch = now + 1s;
			int budget = 3000;
			if (Find(root, a_clip, budget)) {
				REX::INFO("HUD: found rollover name at depth {}", g_state.path.size());
				return true;
			}
			if (!g_state.warned) {
				REX::WARN("HUD: no rollover header yet. Retrying while targeting a matching object");
				g_state.warned = true;
			}
			return false;
		}

		bool Visible(const Value& a_node)
		{
			Value visible;
			return a_node.GetMember("visible", &visible) && visible.IsBoolean() && visible.GetBoolean() &&
			       Number(a_node, "alpha") > 0;
		}

		// StarUI 1.2 creates a TagLabel dynamically and removes/re-adds it on mode
		// switches. Its labelTf is private. Walk the public display list instead.
		bool TagField(Value& a_parent, int a_index, Value& a_field)
		{
			Value label, content, holder, method, type;
			if (a_index < 0 || !Child(a_parent, a_index, label) || !Visible(label)) return false;
			if (!label.GetMember("setExtraIcons", &method) &&
				!(label.Invoke("toString", &type) && type.IsString() &&
					std::string_view(type.GetString()).contains("TagLabel"))) return false;
			return Child(label, 1, content) && Child(content, 0, holder) &&
			       Child(content, 1, a_field) && Visible(a_field) && Number(a_field, "textWidth") > 0;
		}

		bool TagIn(Value& a_parent, Value& a_field)
		{
			if (TagField(a_parent, g_state.labelIndex, a_field)) return true;
			const auto n = std::clamp(static_cast<int>(Number(a_parent, "numChildren")), 0, 128);
			for (int i = n - 1; i >= 0; --i) {
				if (TagField(a_parent, i, a_field)) {
					g_state.labelIndex = i;
					return true;
				}
			}
			return false;
		}

		std::string_view ActiveField(Value& a_widget, Value& a_field)
		{
			Value header, mod, list, name, text;
			if (a_widget.GetMember("mod", &mod) && mod.IsObject() &&
				mod.GetMember("lootList", &list) && list.IsDisplayObject() && Visible(list) &&
				list.GetMember("title_tf", &a_field) && a_field.IsDisplayObject()) return "StarUI LootList";
			if (TagIn(a_widget, a_field)) return "StarUI TagLabel";
			if (a_widget.GetMember("Header_mc", &header) && header.IsDisplayObject() && Visible(header) &&
				header.GetMember("Name_mc", &name) && name.IsDisplayObject() &&
				name.GetMember("Text_mc", &text) && text.IsDisplayObject() &&
				text.GetMember("Text_tf", &a_field) && a_field.IsDisplayObject()) return "vanilla Header_mc";

			// The optional world label lives alongside the reticle, outside the activation widget.
			Value node = a_widget;
			for (int i = 0; i < 5; ++i) {
				Value parent, reticle;
				if (!node.GetMember("parent", &parent) || !parent.IsDisplayObject()) break;
				if (parent.GetMember("Reticle_mc", &reticle) && reticle.IsDisplayObject() &&
					TagIn(reticle, a_field)) return "StarUI world TagLabel";
				node = parent;
			}
			return {};
		}

		bool Named(Value& a_clip, const std::string& a_icon, Value& a_loader)
		{
			const auto name = "SUII_" + a_icon;
			const Value arg(name.c_str());
			return a_clip.Invoke("getChildByName", &a_loader, &arg, 1) && a_loader.IsDisplayObject();
		}

		// ------------------------------------------------------------------ the label's look
		// The icon takes its look from the label beside it, whatever sets it there (the game, StarUI HUD's
		// settings, a theme): the color of its letters as they come out on screen, its opacity, and its
		// shadow or glow.
		constexpr std::array kMultipliers{ "redMultiplier", "greenMultiplier", "blueMultiplier", "alphaMultiplier" };
		constexpr std::array kOffsets{ "redOffset", "greenOffset", "blueOffset", "alphaOffset" };

		struct Color
		{
			std::array<double, 4> multiplier{}, offset{};
		};

		// What everything from the clip up to the stage does to its colors.
		bool ColorOnScreen(const Value& a_clip, Color& a_color)
		{
			Value transform, color;
			if (!a_clip.GetMember("transform", &transform) || !transform.IsObject() ||
				!transform.GetMember("concatenatedColorTransform", &color) || !color.IsObject()) return false;
			for (std::size_t i = 0; i < 4; ++i) {
				a_color.multiplier[i] = Number(color, kMultipliers[i]);
				a_color.offset[i] = Number(color, kOffsets[i]);
			}
			return true;
		}

		// The tint (red, green, blue, alpha) that gives a white shape on the widget the label's color.
		bool LabelTint(Value& a_field, const Value& a_widget, std::array<double, 4>& a_tint)
		{
			Color label, widget;
			if (!ColorOnScreen(a_field, label) || !ColorOnScreen(a_widget, widget)) return false;
			Value format, color;
			const Value first[]{ Value(0), Value(1) };
			if (!a_field.Invoke("getTextFormat", &format, first, 2) || !format.IsObject() || !format.GetMember("color", &color) ||
				!(color.IsUInt() || color.IsInt() || color.IsNumber())) {
				format = a_field;
			}
			const auto rgb = static_cast<std::uint32_t>(std::clamp(Number(format, format.IsDisplayObject() ? "textColor" : "color"), 0.0, 16777215.0));
			const std::array letters{ static_cast<double>(rgb >> 16), static_cast<double>((rgb >> 8) & 0xFF), static_cast<double>(rgb & 0xFF), 255.0 };
			if (widget.multiplier[3] < 0.01) return false;  // faded out
			for (std::size_t i = 0; i < 4; ++i) {
				const auto shown = std::clamp(letters[i] * label.multiplier[i] + label.offset[i], 0.0, 255.0);
				a_tint[i] = widget.multiplier[i] < 0.01 ? 1.0 :  // the widget paints everything one color
				                                          std::clamp((shown - widget.offset[i]) / (widget.multiplier[i] * 255.0), 0.0, 1.0);
			}
			return true;
		}

		void SetTint(Root* a_root, const Value& a_clip, const std::array<double, 4>& a_tint)
		{
			Value transform, color;
			const Value args[]{ Value(a_tint[0]), Value(a_tint[1]), Value(a_tint[2]), Value(a_tint[3]) };
			a_root->CreateObject(&color, "flash.geom.ColorTransform", args, 4);
			if (color.IsObject() && a_clip.GetMember("transform", &transform) && transform.IsObject()) {
				transform.SetMember("colorTransform", color);
			}
		}

		// Whether the game can draw every filter of a list on a clip: plain shadows and glows. It has no
		// pipeline for inner or knocked out ones, bevels and gradients, and crashes on them.
		bool PlainShadows(const Value& a_filters)
		{
			const auto count = Number(a_filters, "length");
			for (int i = 0; i < count; ++i) {
				Value filter, member;
				if (!a_filters.GetMember(std::to_string(i), &filter) || !filter.IsObject()) return false;
				for (const auto* name : { "inner", "knockout" }) {
					if (!filter.GetMember(name, &member) || !member.IsBoolean() || member.GetBoolean()) return false;
				}
				if (filter.GetMember("hideObject", &member) && member.IsBoolean() && member.GetBoolean()) return false;
			}
			return count > 0;
		}

		// The filters on the label, or on what holds it and not the widget too: the nearest ones.
		bool LabelShadow(const Value& a_field, const Value& a_widget, bool a_own, Value& a_filters)
		{
			Value node = a_field;
			for (int i = 0; i < 8; ++i) {
				Value filters, parent, holds;
				if (node.GetMember("filters", &filters) && filters.IsArray() && Number(filters, "length") > 0) {
					a_filters = filters;
					return PlainShadows(filters);
				}
				if (a_own || !node.GetMember("parent", &parent) || !parent.IsDisplayObject() ||
					!parent.Invoke("contains", &holds, &a_widget, 1) || !holds.IsBoolean() || holds.GetBoolean()) return false;
				node = parent;
			}
			return false;
		}

		bool Load(Root* a_root, Value& a_clip, Value& a_loader, bool a_retry = false)
		{
			auto url = "StarUIInjector/HUD/" + g_state.icon + ".swf";
			if (a_retry) {
				Value info, source;
				if (!a_clip.GetMember("loaderInfo", &info) || !info.IsObject() ||
					!info.GetMember("url", &source) || !source.IsString()) return false;
				const std::string base(source.GetString());
				const auto slash = base.find_last_of("/\\");
				if (slash == std::string::npos) return false;
				url = base.substr(0, slash + 1) + url;
			}
			const auto name = "SUII_" + g_state.icon;
			const Value path(url.c_str());
			Value request;
			a_root->CreateObject(&request, "flash.net.URLRequest", &path, 1);
			if (!request.IsObject()) return false;
			if (!a_retry) {
				a_root->CreateObject(&a_loader, "flash.display.Loader");
				if (!a_loader.IsDisplayObject()) return false;
				a_loader.SetMember("visible", Value(false));
				a_loader.SetMember("mouseEnabled", Value(false));
				a_loader.SetMember("mouseChildren", Value(false));
				if (!a_loader.SetMember("name", Value(name.c_str()))) return false;
			}
			if (!a_loader.Invoke("load", nullptr, &request, 1)) return false;
			if (!a_retry && !a_clip.Invoke("addChild", nullptr, &a_loader, 1)) return false;
			g_state.pending = Clock::now();
			g_state.retried = a_retry;
			g_state.positioned = false;
			if (Settings::Get().debugLog) REX::INFO("HUD: requested {}", url);
			return true;
		}
	}

	void Initialize()
	{
		if (!Settings::Get().hudIcons) return;
		if (!Address::IsPresent(RE::ID::PlayerCharacter::Singleton.id())) {
			REX::WARN("HUD disabled: PlayerCharacter singleton unavailable");
			return;
		}
		g_ready = true;
		REX::INFO("HUD rollover icons enabled");
	}

	void Update(RE::UI* a_ui)
	{
		if (!g_ready) return;
		static const RE::BSFixedString menu("HUDMenu");
		const auto movie = a_ui->GetMenuMovie(menu);
		auto* root = movie ? movie->asMovieRoot.get() : nullptr;
		if (root != g_state.root) {
			g_state = {};
			g_state.root = root;
		}
		if (!root) return;
		Pick();
		if (g_state.icon.empty() && g_state.displayed.empty()) return;
		Value clip;
		if (!Resolve(root, clip)) return;

		if (g_state.icon != g_state.displayed && !g_state.displayed.empty()) {
			Value old;
			if (Named(clip, g_state.displayed, old)) old.SetMember("visible", Value(false));
			g_state.displayed.clear();
			g_state.pending = {};
			g_state.positioned = false;
		}
		if (g_state.icon.empty()) return;
		Value field, loader;
		const auto anchor = ActiveField(clip, field);
		Value bounds;
		// Keep loaders on the stable widget, so a detached tag label cannot retain
		// the previous target's icon. Convert the live field's bounds to widget units.
		if (anchor.empty() || Number(field, "textWidth") <= 0 || Number(field, "textHeight") <= 0 ||
			!field.Invoke("getBounds", &bounds, &clip, 1) || !bounds.IsObject() ||
			Number(bounds, "width") <= 0 || Number(bounds, "height") <= 0) {
			if (!g_state.reported && Settings::Get().debugLog) {
				REX::INFO("HUD: waiting for visible label or bounds ({})", anchor);
				g_state.reported = true;
			}
			g_state.positioned = false;
			if (Named(clip, g_state.icon, loader)) loader.SetMember("visible", Value(false));
			return;
		}
		if (g_state.displayed.empty()) {
			g_state.pending = Clock::now();
			g_state.retried = false;
		}
		if (!Named(clip, g_state.icon, loader) && !Load(root, clip, loader)) {
			REX::WARN("HUD: could not create loader for {}", g_state.icon);
			g_state.icon.clear();
			return;
		}
		g_state.displayed = g_state.icon;
		Value content;
		if (!loader.GetMember("content", &content) || !content.IsDisplayObject()) {
			if (g_state.pending == Clock::time_point{}) return;
			if (Clock::now() - g_state.pending < 2s) return;
			if (!g_state.retried && Load(root, clip, loader, true)) return;
			REX::WARN("HUD: could not load {}.swf. Check Interface/StarUIInjector/HUD", g_state.icon);
			g_state.icon.clear();
			return;
		}
		if (g_state.pending != Clock::time_point{}) {
			g_state.pending = {};
			if (Settings::Get().debugLog) REX::INFO("HUD: loaded {}.swf", g_state.icon);
		}
		const auto sx = Number(bounds, "width") / std::max(1.0, Number(field, "width"));
		const auto sy = Number(bounds, "height") / std::max(1.0, Number(field, "height"));
		const auto width = Number(field, "textWidth") * sx;
		const auto height = Number(field, "textHeight") * sy;
		const auto x = Number(bounds, "x");
		const auto y = Number(bounds, "y");
		const bool placed = g_state.positioned && anchor == g_state.anchor;

		// The color goes on the picture inside the loader, so it leaves the shadow (on the loader) alone,
		// as the label's does. In the loot list's header it goes on the loader itself, where themes that
		// color the icon themselves (by its name, SUII_<icon>) put theirs. It is only set when the label's
		// changes, so theirs stays.
		constexpr std::array white{ 1.0, 1.0, 1.0, 1.0 };
		const bool           list = anchor == "StarUI LootList";
		if (!placed) {
			SetTint(root, list ? content : loader, white);
			g_state.tint.fill(-1);
		}
		if (std::array<double, 4> tint{}; LabelTint(field, clip, tint) &&
			std::ranges::any_of(std::views::iota(0, 4), [&](int i) { return std::abs(tint[i] - g_state.tint[i]) > 0.004; })) {
			if (Settings::Get().debugLog && g_state.tint[0] < 0) {
				REX::INFO("HUD: {} takes its label's color ({:.2f}, {:.2f}, {:.2f}), opacity {:.2f}", g_state.icon, tint[0], tint[1], tint[2], tint[3]);
			}
			SetTint(root, list ? loader : content, tint);
			g_state.tint = tint;
		}
		if (placed && width == g_state.width && height == g_state.height && x == g_state.x && y == g_state.y &&
			sx == g_state.sx && sy == g_state.sy) return;

		// StarUI centers its entire content sprite, leaving its text left aligned.
		// The vanilla field can instead center the text within a wider rectangle.
		double left = x;
		if (anchor == "vanilla Header_mc") {
			Value metrics;
			const Value zero(0);
			if (field.Invoke("getLineMetrics", &metrics, &zero, 1) && metrics.IsObject()) {
				left += Number(metrics, "x") * sx;
			}
		}
		// StarUI TagLabel uses a 26-unit IconTagHolder at (0,0) and starts the
		// text at (30,1). Use that grid even if text auto-shrinks for long names.
		const bool tagLabel = anchor == "StarUI TagLabel" || anchor == "StarUI world TagLabel";
		const auto size = tagLabel ? 26.0 * sy : std::clamp(height, 10.0, 48.0);
		const auto iconX = left - size - 4 * sx;
		const auto iconY = tagLabel ? y - sy : y + 2 * sy + (height - size) / 2;
		// The loader has the label's scale, and the picture the rest, so a shadow comes out as the label's.
		const auto scale = list || sy <= 0 ? size / 64 : sy;
		loader.SetMember("scaleX", Value(scale));
		loader.SetMember("scaleY", Value(scale));
		content.SetMember("scaleX", Value(size / 64 / scale));
		content.SetMember("scaleY", Value(size / 64 / scale));
		loader.SetMember("x", Value(iconX));
		loader.SetMember("y", Value(iconY));
		if (Value shadow; LabelShadow(field, clip, list, shadow)) {
			loader.SetMember("filters", shadow);
			g_state.filtered.insert(g_state.icon);
		} else if (g_state.filtered.erase(g_state.icon)) {
			Value none;
			root->CreateArray(&none);
			loader.SetMember("filters", none);
		}
		loader.SetMember("visible", Value(true));
		if ((!g_state.positioned || g_state.anchor != anchor) && Settings::Get().debugLog) {
			REX::INFO("HUD: {} on {} at ({:.1f}, {:.1f}), size {:.1f}, loader {:.1f} x {:.1f}, visible {}, {}",
				g_state.icon, anchor, iconX, iconY, size, Number(loader, "width"), Number(loader, "height"), Visible(loader),
				g_state.filtered.contains(g_state.icon) ? "with its shadow" : "no shadow");
		}
		g_state.anchor = anchor;
		g_state.width = width;
		g_state.height = height;
		g_state.sx = sx;
		g_state.sy = sy;
		g_state.x = x;
		g_state.y = y;
		g_state.positioned = true;
	}
}
