#pragma once

// The rule files: every .ini in Data/SFSE/Plugins/StarUIInjector, read in name order.
//
//   [Tags]
//   ; name = icon class [| fallback class ...], color (RRGGBB), sort
//   fuel = StarUIInjector.FuelCan | Tags.GasCylinder, F0A848, 112
//
//   [Items]
//   ; Plugin.esm|local FormID = tag (one from [Tags], or one of StarUI's own, such as rgas)
//   rbt_RealFuel_RE.esm|909 = fuel
//
//   [EditorIDs]
//   ; EditorID pattern = tag[, record types]; * is any run of characters, ? any one; case doesn't matter
//   MOS_*_bottom* = pants
//
//   [Names]
//   ; name pattern = tag[, record types] (the base item's name, in the game's language)
//   * Jacket = jacket, ARMO
//
//   [Colors]
//   ; EditorID pattern = RRGGBB[, record types]: the item's icon in that color
//   *Crimson* = DC2840, ARMO
//
//   [NameColors]
//   ; name pattern = RRGGBB[, record types]
//   UC * = 4C8DF0, ARMO
//
//   [ItemColors]
//   ; Plugin.esm|local FormID = RRGGBB: one item's color, before any [Colors] or [NameColors] rule.
//   ; UserColors.ini, which the color picker writes, comes before every other file's.
//   Starfield.esm|2B559C = DC2840
//
//   [ItemIcons]
//   ; Plugin.esm|local FormID = icon class [| fallback ...][, RRGGBB]: one item's icon (and color); the
//   ; item keeps its tag. Before any [Variants] rule.
//   Starfield.esm|3A21 = SettledSystemsFood.Item00003A21 | Tags.Soup, D8D060
//
// StarUI's icons are written Tags.X, Cats.X, Icon.X or Rarity.X (StarUI's package, M8r.Starfield.Gfx,
// goes in front); any other class is written in full, such as StarUIInjector.Pants from the plugin's
// icon library. The first class that exists in the menu is used.
//
// An item's tag: its [Items] rule, else the first [EditorIDs] or [Names] pattern it matches, in file
// and line order. Its color: the first [Colors] or [NameColors] pattern it matches, in file and line
// order; the color applies to whatever tag the item ends up with (a rule's or StarUI's own), and needs
// StarUI's parser patched (bPatchStarUIParser).
namespace SUII::Rules
{
	struct Tag
	{
		std::string              name;
		std::vector<std::string> iconClasses;  // full class names, in order of preference
		std::uint32_t color{ 0xFFFFFF };
		std::int32_t  sort{ 500 };
		std::string              source;  // the rule file, for the log
	};

	// Reads the rule files and works out each item's FormID in this load order. Call once the game's
	// data is loaded (kPostDataLoad).
	void Load();

	// HUD rules use the base record and a lower-case record signature.
	std::string HudIcon(std::uint32_t a_id, std::string_view a_type, std::string_view a_editorID);

	// The tag for a base form, or nullptr. EditorID matches are worked out once per form and kept.
	const std::string* TagFor(std::uint32_t a_formID);

	// The color for a base form: the user's (UserColors.ini), else an [ItemColors] line's, else the
	// first [Colors] or [NameColors] rule's. Pattern matches are worked out once per form.
	std::optional<std::uint32_t> ColorFor(std::uint32_t a_formID);

	// The color for a base form without the user's: the rule files' alone.
	std::optional<std::uint32_t> RuleColorFor(std::uint32_t a_formID);

	// The color the user picked for a base form (UserColors.ini), if any.
	std::optional<std::uint32_t> UserColor(std::uint32_t a_formID);

	// Sets the user's color for a base form (nullopt: removes it) and rewrites UserColors.ini. False
	// when the form can't be written there (one made during the game) or the file can't be written;
	// the color lasts for the game session either way.
	bool SetUserColor(std::uint32_t a_formID, std::optional<std::uint32_t> a_color);

	// The form's EditorID, or "".
	std::string EditorID(std::uint32_t a_formID);

	// The form's name, or "".
	std::string Name(std::uint32_t a_formID);

	std::size_t ColorCount();

	// ------------------------------------------------------------------ variants and name icons
	// What the plugin knows about one menu entry when StarUI parses it.
	enum Damage : std::uint32_t
	{
		kPhysical = 1 << 0,  // the menu data's iElementalType 0
		kElectric = 1 << 1,  // 1
		kEM = 1 << 2,        // 2, electromagnetic
		kEnergy = 1 << 3,    // 3
	};

	// The damage family of Damage flags: "em" (any EM), "particle" (physical with energy or electric),
	// "electric" (electric alone), "energy", "physical", or "" (none).
	std::string_view DamageFamily(std::uint32_t a_damage);

	// [DamageColors]: "family = RRGGBB" (blank: the tag's own color). The color of a_damage's family;
	// electric falls back to energy's.
	std::optional<std::uint32_t> DamageColor(std::uint32_t a_damage);

	struct Entry
	{
		std::uint32_t formID{ 0 };
		std::string   tag;          // the item's tag so far (a rule's or StarUI's)
		std::uint32_t damage{ 0 };  // Damage flags, from the entry's aElementalStats
		bool          quest{ false };  // a quest item the player carries
	};

	// [Variants]: "tag | tag + condition & condition = icon class [| fallback ...], RRGGBB" gives
	// items with one of those tags that meet the conditions a copy of the tag with another icon and/or
	// color. The color "next" takes the color (and only the color) of the next line below that the
	// item meets: one line for the icon, another for the color.
	struct Variant
	{
		std::string                  id;           // "v3", unique in the session
		std::vector<std::string>     iconClasses;  // empty: the tag's own icon
		std::optional<std::uint32_t> color;        // empty: the tag's own color
		bool                         damageColor{ false };  // "damage" for the color: [DamageColors]' color for the item's damage
		bool                         colorNext{ false };    // "next" for the color: the next matching line's color
		std::string                  text;         // the rule as written, for the log
		std::string                  source;
	};

	// The item's [ItemIcons] line, else the first [Variants] rule the entry meets, or nullptr. An
	// [ItemIcons] line is a variant of whatever tag the item has ("next" for its color takes the color
	// of the first [Variants] line it meets).
	const Variant* VariantFor(const Entry& a_entry);

	// [NameIcons]: "condition & condition = character(s), RRGGBB". The icons of every rule the entry
	// meets, in order (an icon whose first character is already shown is skipped; at most a_max), with
	// a_spacing pixels after each picture in them, as HTML for StarUI's name field; "" for none.
	std::string NameIcons(const Entry& a_entry, std::size_t a_max, std::uint32_t a_spacing);

	std::size_t VariantCount();  // [Variants] rules and [ItemIcons] lines
	std::size_t NameIconCount();
	bool        WantsQuestItems();  // some rule has the quest condition

	// The icon libraries to load into StarUI's menus: every .swf in Data/Interface/StarUIInjector,
	// in name order (file names only).
	const std::vector<std::string>& IconLibraries();

	std::size_t PatternCount();

	const std::vector<Tag>& Tags();

	std::size_t ItemCount();

	// "Plugin.esm|909" for a FormID in this load order, for the log.
	std::string Describe(std::uint32_t a_formID);
}
