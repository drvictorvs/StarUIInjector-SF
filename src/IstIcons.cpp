#include "IstIcons.h"

#include <zlib.h>

#ifndef SUII_ISTICONS_TEST
#	include "Settings.h"
#endif

namespace SUII::IstIcons
{
	namespace
	{
		// The font fontconfig_en.txt maps $MAIN_Font to, which IconSortingTags' name icons use; any
		// other font with its icons will do.
		constexpr std::string_view kFont = "NB Architekt Light";
		constexpr std::uint32_t    kFirst = 0xE000, kLast = 0xF8FF;  // Unicode's private use area
		constexpr double           kInk = 56.0;                     // the icon's longer side, in grid units (of 64)
		constexpr std::int32_t     kTwips = 20;

		// ------------------------------------------------------------------ reading
		class BitReader
		{
		public:
			explicit BitReader(std::span<const std::uint8_t> a_data) :
				_data(a_data) {}

			std::uint32_t U(std::uint32_t a_bits)
			{
				std::uint32_t v = 0;
				for (std::uint32_t i = 0; i < a_bits; ++i) {
					if ((_pos >> 3) >= _data.size()) {
						_overrun = true;
						return v;
					}
					v = (v << 1) | ((_data[_pos >> 3] >> (7 - (_pos & 7))) & 1u);
					++_pos;
				}
				return v;
			}

			std::int32_t S(std::uint32_t a_bits)
			{
				const auto v = U(a_bits);
				if (a_bits == 0) {
					return 0;
				}
				return (v & (1u << (a_bits - 1))) ? static_cast<std::int32_t>(v) - static_cast<std::int32_t>(1u << a_bits) :
				                                     static_cast<std::int32_t>(v);
			}

			bool Overrun() const { return _overrun; }

		private:
			std::span<const std::uint8_t> _data;
			std::size_t                   _pos{ 0 };
			bool                          _overrun{ false };
		};

		std::uint16_t U16(std::span<const std::uint8_t> a_data, std::size_t a_at)
		{
			return static_cast<std::uint16_t>(a_data[a_at] | (a_data[a_at + 1] << 8));
		}

		std::uint32_t U32(std::span<const std::uint8_t> a_data, std::size_t a_at)
		{
			return static_cast<std::uint32_t>(a_data[a_at] | (a_data[a_at + 1] << 8) | (a_data[a_at + 2] << 16)) |
			       (static_cast<std::uint32_t>(a_data[a_at + 3]) << 24);
		}

		struct Box
		{
			double left{ std::numeric_limits<double>::max() }, top{ std::numeric_limits<double>::max() };
			double right{ std::numeric_limits<double>::lowest() }, bottom{ std::numeric_limits<double>::lowest() };

			void Add(double a_x, double a_y)
			{
				left = std::min(left, a_x);
				right = std::max(right, a_x);
				top = std::min(top, a_y);
				bottom = std::max(bottom, a_y);
			}

			bool Empty() const { return right < left || bottom < top; }
		};

		// The extreme of a quadratic curve's coordinate between its ends, if it has one there.
		void AddCurve(Box& a_box, double a_x0, double a_y0, double a_cx, double a_cy, double a_x1, double a_y1)
		{
			const auto extreme = [](double a_p0, double a_p1, double a_p2) -> std::optional<double> {
				const double d = a_p0 - 2 * a_p1 + a_p2;
				if (std::abs(d) < 1e-9) {
					return std::nullopt;
				}
				const double t = (a_p0 - a_p1) / d;
				if (t <= 0 || t >= 1) {
					return std::nullopt;
				}
				return t;
			};
			const auto at = [](double a_p0, double a_p1, double a_p2, double a_t) {
				return (1 - a_t) * (1 - a_t) * a_p0 + 2 * (1 - a_t) * a_t * a_p1 + a_t * a_t * a_p2;
			};
			if (const auto t = extreme(a_x0, a_cx, a_x1)) {
				a_box.Add(at(a_x0, a_cx, a_x1, *t), at(a_y0, a_cy, a_y1, *t));
			}
			if (const auto t = extreme(a_y0, a_cy, a_y1)) {
				a_box.Add(at(a_x0, a_cx, a_x1, *t), at(a_y0, a_cy, a_y1, *t));
			}
			a_box.Add(a_x1, a_y1);
		}

		// The box a glyph's outline fills, in its units (20480 to the em in DefineFont3); nullopt for
		// an empty glyph or one that isn't a plain font outline.
		std::optional<Box> OutlineBox(std::span<const std::uint8_t> a_shape)
		{
			if (a_shape.empty()) {
				return std::nullopt;
			}
			BitReader          bits(a_shape);
			const std::uint32_t fillBits = bits.U(4);
			const std::uint32_t lineBits = bits.U(4);
			if (fillBits == 0) {
				return std::nullopt;
			}
			Box          box;
			std::int32_t x = 0, y = 0;
			bool         edges = false;
			for (std::size_t records = 0; records < 100000; ++records) {
				if (bits.Overrun()) {
					return std::nullopt;
				}
				if (bits.U(1) == 0) {  // style change, or the end
					const auto flags = bits.U(5);
					if (flags == 0) {
						if (!edges || box.Empty()) {
							return std::nullopt;
						}
						return box;
					}
					if (flags & 0x10) {  // new styles: not in a font's glyphs
						return std::nullopt;
					}
					if (flags & 0x01) {
						const auto n = bits.U(5);
						x = bits.S(n);
						y = bits.S(n);
						box.Add(x, y);
					}
					if (flags & 0x02) {
						bits.U(fillBits);
					}
					if (flags & 0x04) {
						bits.U(fillBits);
					}
					if (flags & 0x08) {
						bits.U(lineBits);
					}
				} else if (bits.U(1) == 1) {  // straight edge
					const auto n = bits.U(4) + 2;
					if (bits.U(1) == 1) {
						x += bits.S(n);
						y += bits.S(n);
					} else if (bits.U(1) == 1) {
						y += bits.S(n);
					} else {
						x += bits.S(n);
					}
					box.Add(x, y);
					edges = true;
				} else {  // curved edge
					const auto         n = bits.U(4) + 2;
					const std::int32_t cx = x + bits.S(n), cy = y + bits.S(n);
					const std::int32_t ax = cx + bits.S(n), ay = cy + bits.S(n);
					AddCurve(box, x, y, cx, cy, ax, ay);
					x = ax;
					y = ay;
					edges = true;
				}
			}
			return std::nullopt;
		}

		struct Glyph
		{
			std::uint32_t                 code{ 0 };
			std::span<const std::uint8_t> shape;
			Box                           box;
		};

		struct Font
		{
			std::string        name;
			std::vector<Glyph> glyphs;  // the private-use ones with an outline, by code
		};

		// The fonts of a SWF/GFX file (DefineFont3 tags) with their private-use glyphs.
		std::vector<Font> ReadFonts(std::span<const std::uint8_t> a_data)
		{
			std::vector<Font> fonts;
			if (a_data.size() < 9) {
				return fonts;
			}
			const std::uint32_t frameBits = a_data[0] >> 3;
			std::size_t         pos = (5 + frameBits * 4 + 7) / 8 + 4;
			while (pos + 2 <= a_data.size()) {
				const auto   codeLength = U16(a_data, pos);
				const auto   code = codeLength >> 6;
				std::size_t length = codeLength & 0x3F;
				pos += 2;
				if (length == 0x3F) {
					if (pos + 4 > a_data.size()) {
						break;
					}
					length = U32(a_data, pos);
					pos += 4;
				}
				if (pos + length > a_data.size()) {
					break;
				}
				const auto body = a_data.subspan(pos, length);
				pos += length;
				if (code == 0) {
					break;
				}
				if (code != 75 || body.size() < 7) {  // DefineFont3
					continue;
				}
				const std::uint8_t flags = body[2];
				const std::size_t  nameLength = body[4];
				if (5 + nameLength + 2 > body.size()) {
					continue;
				}
				Font font;
				font.name.assign(reinterpret_cast<const char*>(body.data() + 5), nameLength);
				while (!font.name.empty() && font.name.back() == '\0') {
					font.name.pop_back();
				}
				std::size_t       q = 5 + nameLength;
				const std::size_t count = U16(body, q);
				q += 2;
				const bool        wideOffsets = flags & 0x08;
				const std::size_t width = wideOffsets ? 4 : 2;
				if (q + (count + 1) * width > body.size()) {
					continue;
				}
				std::vector<std::size_t> offsets(count + 1);
				for (std::size_t i = 0; i <= count; ++i) {
					offsets[i] = wideOffsets ? U32(body, q + i * width) : U16(body, q + i * width);
				}
				const std::size_t codes = q + offsets[count];
				if (codes + count * 2 > body.size()) {
					continue;
				}
				for (std::size_t i = 0; i < count; ++i) {
					const std::uint32_t c = U16(body, codes + i * 2);
					if (c < kFirst || c > kLast) {
						continue;
					}
					const std::size_t begin = q + offsets[i];
					const std::size_t end = q + offsets[i + 1];
					if (begin >= end || end > codes) {
						continue;
					}
					Glyph glyph{ c, body.subspan(begin, end - begin), {} };
					if (const auto box = OutlineBox(glyph.shape)) {
						glyph.box = *box;
						font.glyphs.push_back(glyph);
					}
				}
				if (!font.glyphs.empty()) {
					std::ranges::sort(font.glyphs, {}, &Glyph::code);
					fonts.push_back(std::move(font));
				}
			}
			return fonts;
		}

		// ------------------------------------------------------------------ writing
		class BitWriter
		{
		public:
			void U(std::uint32_t a_bits, std::uint32_t a_value)
			{
				for (std::uint32_t i = a_bits; i-- > 0;) {
					Bit((a_value >> i) & 1u);
				}
			}

			void S(std::uint32_t a_bits, std::int32_t a_value)
			{
				U(a_bits, static_cast<std::uint32_t>(a_value) & (a_bits >= 32 ? 0xFFFFFFFFu : ((1u << a_bits) - 1)));
			}

			std::vector<std::uint8_t> Bytes() const { return _bytes; }

		private:
			void Bit(std::uint32_t a_bit)
			{
				if (_used == 0) {
					_bytes.push_back(0);
				}
				if (a_bit) {
					_bytes.back() |= static_cast<std::uint8_t>(0x80 >> _used);
				}
				_used = (_used + 1) & 7;
			}

			std::vector<std::uint8_t> _bytes;
			std::uint32_t             _used{ 0 };
		};

		std::uint32_t SignedBits(std::initializer_list<std::int64_t> a_values)
		{
			std::uint32_t n = 1;
			for (const auto v : a_values) {
				while (!(v >= -(std::int64_t{ 1 } << (n - 1)) && v < (std::int64_t{ 1 } << (n - 1)))) {
					++n;
				}
			}
			return n;
		}

		void WriteRect(BitWriter& a_bits, std::int32_t a_xmin, std::int32_t a_xmax, std::int32_t a_ymin, std::int32_t a_ymax)
		{
			const auto n = SignedBits({ a_xmin, a_xmax, a_ymin, a_ymax });
			a_bits.U(5, n);
			for (const auto v : { a_xmin, a_xmax, a_ymin, a_ymax }) {
				a_bits.S(n, v);
			}
		}

		void Append(std::vector<std::uint8_t>& a_out, std::span<const std::uint8_t> a_bytes)
		{
			a_out.insert(a_out.end(), a_bytes.begin(), a_bytes.end());
		}

		void Put16(std::vector<std::uint8_t>& a_out, std::uint32_t a_value)
		{
			a_out.push_back(static_cast<std::uint8_t>(a_value));
			a_out.push_back(static_cast<std::uint8_t>(a_value >> 8));
		}

		void Put32(std::vector<std::uint8_t>& a_out, std::uint32_t a_value)
		{
			Put16(a_out, a_value & 0xFFFF);
			Put16(a_out, a_value >> 16);
		}

		void Tag(std::vector<std::uint8_t>& a_out, std::uint32_t a_code, std::span<const std::uint8_t> a_data)
		{
			if (a_data.size() >= 0x3F || a_code == 32 || a_code == 39 || a_code == 82) {
				Put16(a_out, (a_code << 6) | 0x3F);
				Put32(a_out, static_cast<std::uint32_t>(a_data.size()));
			} else {
				Put16(a_out, (a_code << 6) | static_cast<std::uint32_t>(a_data.size()));
			}
			Append(a_out, a_data);
		}

		void U30(std::vector<std::uint8_t>& a_out, std::uint32_t a_value)
		{
			do {
				std::uint8_t b = a_value & 0x7F;
				a_value >>= 7;
				if (a_value) {
					b |= 0x80;
				}
				a_out.push_back(b);
			} while (a_value);
		}

		enum class Base
		{
			kStarUI,     // StarUI's M8r.Starfield.Gfx.IconBaseAdapt, as StarUI's own icons and the plugin's
			kMovieClip,  // flash.display.MovieClip, which the game's favorites menu wants
		};

		// The DoABC for the icon classes (full names): each a subclass of a_base, in a script of its own,
		// as Flash's compiler writes them.
		std::vector<std::uint8_t> ClassesAbc(const std::vector<std::string>& a_classes, Base a_base)
		{
			std::vector<std::string>                          strings{ "" };
			std::vector<std::pair<std::uint8_t, std::uint32_t>> namespaces{ { 0, 0 } };
			std::vector<std::pair<std::uint32_t, std::uint32_t>> multinames{ { 0, 0 } };
			std::unordered_map<std::string, std::uint32_t>    stringIndex;
			const auto string = [&](std::string_view a_text) {
				const std::string key(a_text);
				if (const auto it = stringIndex.find(key); it != stringIndex.end()) {
					return it->second;
				}
				strings.push_back(key);
				return stringIndex[key] = static_cast<std::uint32_t>(strings.size() - 1);
			};
			const auto ns = [&](std::uint8_t a_kind, std::string_view a_name) {
				const std::pair<std::uint8_t, std::uint32_t> key{ a_kind, string(a_name) };
				namespaces.push_back(key);  // each one new: a class's protected namespace is its own
				return static_cast<std::uint32_t>(namespaces.size() - 1);
			};
			std::unordered_map<std::string, std::uint32_t> packageIndex;
			const auto qname = [&](std::string_view a_package, std::string_view a_name) {
				const std::string package(a_package);
				std::uint32_t     space;
				if (const auto it = packageIndex.find(package); it != packageIndex.end()) {
					space = it->second;
				} else {
					space = packageIndex[package] = ns(0x16, a_package);
				}
				multinames.emplace_back(space, string(a_name));
				return static_cast<std::uint32_t>(multinames.size() - 1);
			};

			constexpr std::pair<std::string_view, std::string_view> kChain[]{
				{ "", "Object" }, { "flash.events", "EventDispatcher" }, { "flash.display", "DisplayObject" },
				{ "flash.display", "InteractiveObject" }, { "flash.display", "DisplayObjectContainer" }, { "flash.display", "Sprite" },
			};
			constexpr std::pair<std::string_view, std::string_view> kStarUI[]{
				{ "M8r.Starfield.Gfx", "SpriteExtended" }, { "M8r.Starfield.Gfx", "IconBase" }, { "M8r.Starfield.Gfx", "IconBaseAdapt" }
			};
			std::vector<std::uint32_t> chain;
			for (const auto& [package, name] : kChain) {
				chain.push_back(qname(package, name));
			}
			if (a_base == Base::kStarUI) {
				for (const auto& [package, name] : kStarUI) {
					chain.push_back(qname(package, name));
				}
			} else {
				chain.push_back(qname("flash.display", "MovieClip"));
			}
			const auto base = chain.back();
			const auto depth = static_cast<std::uint32_t>(chain.size());

			std::vector<std::uint8_t> instances, classes, scripts, bodies;
			std::uint32_t             methods = 0;
			const auto                body = [&](std::uint32_t a_method, std::uint32_t a_stack, std::uint32_t a_locals, std::uint32_t a_init,
                              std::uint32_t a_max, const std::vector<std::uint8_t>& a_code) {
                U30(bodies, a_method);
                U30(bodies, a_stack);
                U30(bodies, a_locals);
                U30(bodies, a_init);
                U30(bodies, a_max);
                U30(bodies, static_cast<std::uint32_t>(a_code.size()));
                Append(bodies, a_code);
                U30(bodies, 0);  // exceptions
                U30(bodies, 0);  // traits
			};
			for (std::uint32_t index = 0; index < a_classes.size(); ++index) {
				const std::string_view full = a_classes[index];
				const auto             dot = full.rfind('.');
				const auto             package = dot == std::string_view::npos ? std::string_view() : full.substr(0, dot);
				const auto             name = dot == std::string_view::npos ? full : full.substr(dot + 1);
				const auto             cls = qname(package, name);
				const auto             protectedNs = ns(0x18, package.empty() ? std::string(name) : std::string(package) + ":" + std::string(name));
				const auto  iinit = methods, cinit = methods + 1, sinit = methods + 2;
				methods += 3;
				U30(instances, cls);
				U30(instances, base);
				instances.push_back(0x09);  // sealed, protected namespace
				U30(instances, protectedNs);
				U30(instances, 0);  // interfaces
				U30(instances, iinit);
				U30(instances, 0);  // traits
				U30(classes, cinit);
				U30(classes, 0);
				U30(scripts, sinit);
				U30(scripts, 1);
				U30(scripts, cls);
				scripts.push_back(0x04);  // class trait
				U30(scripts, 1);
				U30(scripts, index);

				std::vector<std::uint8_t> code{ 0xD0, 0x30, 0x5D };  // getlocal0, pushscope, findpropstrict cls
				U30(code, cls);
				for (const auto m : chain) {
					code.push_back(0x60);  // getlex
					U30(code, m);
					code.push_back(0x30);  // pushscope
				}
				code.push_back(0x60);
				U30(code, base);
				code.push_back(0x58);  // newclass
				U30(code, index);
				code.insert(code.end(), depth, 0x1D);  // popscope
				code.push_back(0x68);                  // initproperty cls
				U30(code, cls);
				code.push_back(0x47);  // returnvoid
				body(iinit, 1, 1, depth + 3, depth + 4, { 0xD0, 0x30, 0xD0, 0x49, 0x00, 0x47 });
				body(cinit, 1, 1, depth + 2, depth + 3, { 0xD0, 0x30, 0x47 });
				body(sinit, 2, 1, 1, depth + 2, code);
			}

			std::vector<std::uint8_t> out{ 0x10, 0x00, 0x2E, 0x00 };  // minor 16, major 46
			U30(out, 0);                                                // ints
			U30(out, 0);                                                // uints
			U30(out, 0);                                                // doubles
			U30(out, static_cast<std::uint32_t>(strings.size()));
			for (std::size_t i = 1; i < strings.size(); ++i) {
				U30(out, static_cast<std::uint32_t>(strings[i].size()));
				out.insert(out.end(), strings[i].begin(), strings[i].end());
			}
			U30(out, static_cast<std::uint32_t>(namespaces.size()));
			for (std::size_t i = 1; i < namespaces.size(); ++i) {
				out.push_back(namespaces[i].first);
				U30(out, namespaces[i].second);
			}
			U30(out, 0);  // namespace sets
			U30(out, static_cast<std::uint32_t>(multinames.size()));
			for (std::size_t i = 1; i < multinames.size(); ++i) {
				out.push_back(0x07);  // QName
				U30(out, multinames[i].first);
				U30(out, multinames[i].second);
			}
			U30(out, methods);
			for (std::uint32_t i = 0; i < methods; ++i) {
				out.insert(out.end(), { 0, 0, 0, 0 });  // no parameters, any return type, no name, no flags
			}
			U30(out, 0);  // metadata
			U30(out, static_cast<std::uint32_t>(a_classes.size()));
			Append(out, instances);
			Append(out, classes);
			U30(out, static_cast<std::uint32_t>(a_classes.size()));
			Append(out, scripts);
			U30(out, methods);
			Append(out, bodies);
			return out;
		}

		// The bytes of a SWF or GFX file after its 8-byte header, unpacked into a_unpacked when they are
		// compressed; nothing, with a_error set, for a file that isn't one.
		std::span<const std::uint8_t> Unpack(std::span<const std::uint8_t> a_file, std::vector<std::uint8_t>& a_unpacked, std::string& a_error)
		{
			if (a_file.size() < 8) {
				a_error = "is too short";
				return {};
			}
			const std::uint8_t kind = a_file[0];
			if ((kind != 'C' && kind != 'F' && kind != 'G') || ((a_file[1] != 'W' || a_file[2] != 'S') && (a_file[1] != 'F' || a_file[2] != 'X'))) {
				a_error = "is not a SWF or GFX file";
				return {};
			}
			if (kind != 'C') {
				return a_file.subspan(8);
			}
			const std::uint32_t length = U32(a_file, 4);  // CWS or CFX: zlib after the header
			if (length < 8 || length > 256u * 1024 * 1024) {
				a_error = "has a bad length in its header";
				return {};
			}
			a_unpacked.resize(length - 8);
			uLongf size = static_cast<uLongf>(a_unpacked.size());
			if (uncompress(a_unpacked.data(), &size, a_file.data() + 8, static_cast<uLong>(a_file.size() - 8)) != Z_OK) {
				a_error = "can't be unpacked";
				return {};
			}
			a_unpacked.resize(size);
			return a_unpacked;
		}

		// A SWF file (CWS) of a body; empty if it can't be packed.
		std::vector<std::uint8_t> Pack(const std::vector<std::uint8_t>& a_body)
		{
			uLongf                    packedSize = compressBound(static_cast<uLong>(a_body.size()));
			std::vector<std::uint8_t> packed(8 + packedSize);
			if (compress2(packed.data() + 8, &packedSize, a_body.data(), static_cast<uLong>(a_body.size()), Z_BEST_COMPRESSION) != Z_OK) {
				return {};
			}
			packed.resize(8 + packedSize);
			packed[0] = 'C';
			packed[1] = 'W';
			packed[2] = 'S';
			packed[3] = 10;
			const auto total = static_cast<std::uint32_t>(8 + a_body.size());
			for (int i = 0; i < 4; ++i) {
				packed[4 + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(total >> (8 * i));
			}
			return packed;
		}

		// ExportAssets, the classes and SymbolClass: the end of an icon library, for its sprites' ids and
		// full class names.
		void Classes(std::vector<std::uint8_t>& a_body, const std::vector<std::pair<std::uint16_t, std::string>>& a_symbols, Base a_base)
		{
			std::vector<std::uint8_t> listing;
			std::vector<std::string>  names;
			Put16(listing, static_cast<std::uint32_t>(a_symbols.size()));
			for (const auto& [symbol, name] : a_symbols) {
				Put16(listing, symbol);
				listing.insert(listing.end(), name.begin(), name.end());
				listing.push_back(0);
				names.push_back(name);
			}
			Tag(a_body, 56, listing);                                 // ExportAssets
			std::vector<std::uint8_t>  abc{ 0x01, 0x00, 0x00, 0x00 };  // DoABC: lazy initialization
			constexpr std::string_view kName = "StarUIInjector";
			abc.insert(abc.end(), kName.begin(), kName.end());
			abc.push_back(0);
			Append(abc, ClassesAbc(names, a_base));
			Tag(a_body, 82, abc);
			Tag(a_body, 76, listing);  // SymbolClass
		}

		std::string Hex(std::uint32_t a_code)
		{
			constexpr char kDigits[] = "0123456789ABCDEF";
			std::string    out(4, '0');
			for (int i = 3; i >= 0; --i) {
				out[static_cast<std::size_t>(i)] = kDigits[a_code & 0xF];
				a_code >>= 4;
			}
			return out;
		}
	}

	Library Generate(std::span<const std::uint8_t> a_fonts, const std::set<std::uint32_t>* a_only)
	{
		Library library;
		std::vector<std::uint8_t> unpacked;
		const auto                data = Unpack(a_fonts, unpacked, library.error);
		if (data.empty()) {
			return library;
		}

		const auto fonts = ReadFonts(data);
		const auto font = std::ranges::find_if(fonts, [](const Font& a_font) { return a_font.name == kFont; });
		const auto chosen = font != fonts.end() ? font : std::ranges::max_element(fonts, {}, [](const Font& a_font) { return a_font.glyphs.size(); });
		if (chosen == fonts.end() || chosen->glyphs.empty()) {
			library.error = "no font in it has private-use characters (IconSortingTags' icons)";
			return library;
		}
		library.font = chosen->name;

		std::vector<std::uint8_t> body;
		{
			BitWriter frame;
			WriteRect(frame, 0, 64 * kTwips, 0, 64 * kTwips);
			Append(body, frame.Bytes());
		}
		body.insert(body.end(), { 0x00, 0x3C, 0x01, 0x00 });  // 60 fps, one frame
		Tag(body, 69, std::vector<std::uint8_t>{ 0x09, 0, 0, 0 });  // FileAttributes: ActionScript 3, use network
		Tag(body, 9, std::vector<std::uint8_t>{ 0, 0, 0 });         // background

		std::vector<std::pair<std::uint16_t, std::string>> symbols;
		std::uint32_t                                     id = 1;
		for (const auto& glyph : chosen->glyphs) {
			if (a_only && !a_only->contains(glyph.code)) {
				continue;
			}
			if (id + 1 > 0xFFFF) {
				break;
			}
			const auto& box = glyph.box;
			const double width = box.right - box.left, height = box.bottom - box.top;
			if (width <= 0 || height <= 0) {
				continue;
			}
			// DefineShape3: the outline as it is in the font (its records use fill style 1), filled white.
			std::vector<std::uint8_t> shape;
			Put16(shape, id);
			{
				BitWriter bounds;
				WriteRect(bounds, static_cast<std::int32_t>(std::floor(box.left)), static_cast<std::int32_t>(std::ceil(box.right)),
					static_cast<std::int32_t>(std::floor(box.top)), static_cast<std::int32_t>(std::ceil(box.bottom)));
				Append(shape, bounds.Bytes());
			}
			shape.insert(shape.end(), { 0x01, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 });  // one solid white fill, no lines
			Append(shape, glyph.shape);
			Tag(body, 32, shape);

			// DefineSprite: the shape scaled and moved so its ink is kInk units on its longer side and
			// centered in the 64-unit grid.
			const double scale = kInk * kTwips / std::max(width, height);
			const auto   tx = static_cast<std::int32_t>(std::lround(32 * kTwips - scale * (box.left + box.right) / 2));
			const auto   ty = static_cast<std::int32_t>(std::lround(32 * kTwips - scale * (box.top + box.bottom) / 2));
			const auto   fixed = static_cast<std::int32_t>(std::lround(scale * 65536));
			std::vector<std::uint8_t> place{ 0x06 };  // PlaceObject2: matrix, character
			Put16(place, 1);                          // depth
			Put16(place, id);
			{
				BitWriter matrix;
				const auto scaleBits = SignedBits({ fixed });
				matrix.U(1, 1);
				matrix.U(5, scaleBits);
				matrix.S(scaleBits, fixed);
				matrix.S(scaleBits, fixed);
				matrix.U(1, 0);  // no rotation
				const auto moveBits = SignedBits({ tx, ty });
				matrix.U(5, moveBits);
				matrix.S(moveBits, tx);
				matrix.S(moveBits, ty);
				Append(place, matrix.Bytes());
			}
			std::vector<std::uint8_t> sprite;
			Put16(sprite, id + 1);
			Put16(sprite, 1);  // one frame
			Tag(sprite, 26, place);
			Tag(sprite, 1, {});
			Tag(sprite, 0, {});
			Tag(body, 39, sprite);

			symbols.emplace_back(static_cast<std::uint16_t>(id + 1), "StarUIInjector.IST_" + Hex(glyph.code));
			id += 2;
		}
		if (symbols.empty()) {
			library.error = a_only ? "has none of the icons the rule files name" : "none of its private-use characters has an outline";
			return library;
		}

		Classes(body, symbols, Base::kStarUI);
		Tag(body, 1, {});
		Tag(body, 0, {});
		library.swf = Pack(body);
		if (library.swf.empty()) {
			library.error = "the library could not be packed";
			return library;
		}
		library.icons = symbols.size();
		return library;
	}

	Copy MovieClips(std::span<const std::uint8_t> a_library)
	{
		Copy                      copy;
		std::vector<std::uint8_t> unpacked;
		const auto                data = Unpack(a_library, unpacked, copy.error);
		if (data.empty()) {
			return copy;
		}
		std::size_t pos = (5 + (data[0] >> 3) * 4 + 7) / 8 + 4;  // the frame size, rate and count
		if (pos > data.size()) {
			copy.error = "is cut short";
			return copy;
		}
		std::vector<std::uint8_t>                          body(data.begin(), data.begin() + static_cast<std::ptrdiff_t>(pos));
		std::vector<std::pair<std::uint16_t, std::string>> symbols;
		while (pos + 2 <= data.size()) {
			const auto  start = pos;
			const auto  codeLength = U16(data, pos);
			const auto  code = codeLength >> 6;
			std::size_t length = codeLength & 0x3F;
			pos += 2;
			if (length == 0x3F) {
				if (pos + 4 > data.size()) {
					break;
				}
				length = U32(data, pos);
				pos += 4;
			}
			if (length > data.size() - pos) {
				break;
			}
			const auto content = data.subspan(pos, length);
			pos += length;
			if (code == 0 || code == 1) {  // End, ShowFrame: written below
				if (code == 0) {
					break;
				}
			} else if (code == 76) {  // SymbolClass: ids and class names
				if (content.size() < 2) {
					continue;
				}
				std::size_t at = 2;
				for (std::uint32_t left = U16(content, 0); left > 0 && at + 2 < content.size(); --left) {
					const auto id = U16(content, at);
					const auto end = std::ranges::find(content.subspan(at + 2), std::uint8_t{ 0 });
					std::string name(content.subspan(at + 2).begin(), end);
					at += 2 + name.size() + 1;
					if (id != 0 && !name.empty()) {  // 0: the movie's own class
						copy.classes.push_back(name);
						symbols.emplace_back(id, std::move(name));
					}
				}
			} else if (code != 56 && code != 72 && code != 82) {  // all but ExportAssets and the old classes
				Append(body, data.subspan(start, pos - start));
			}
		}
		if (symbols.empty()) {
			copy.error = "has no icon classes";
			return copy;
		}
		Classes(body, symbols, Base::kMovieClip);
		Tag(body, 1, {});
		Tag(body, 0, {});
		copy.swf = Pack(body);
		if (copy.swf.empty()) {
			copy.error = "could not be packed";
		}
		return copy;
	}

#ifndef SUII_ISTICONS_TEST
	namespace
	{
		// The characters the rule files name as icon classes: StarUIInjector.IST_XXXX.
		std::set<std::uint32_t> NamedIcons()
		{
			std::set<std::uint32_t> codes;
			std::error_code         ec;
			const std::filesystem::path folder("Data/SFSE/Plugins/StarUIInjector");
			for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
				if (!entry.is_regular_file() || Lower(entry.path().extension().string()) != ".ini") {
					continue;
				}
				std::ifstream     in(entry.path(), std::ios::binary);
				const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
				constexpr std::string_view kPrefix = "StarUIInjector.IST_";
				for (auto at = text.find(kPrefix); at != std::string::npos; at = text.find(kPrefix, at + 1)) {
					const auto start = at + kPrefix.size();
					if (start + 4 > text.size()) {
						break;
					}
					std::uint32_t code = 0;
					bool          hex = true;
					for (std::size_t i = 0; i < 4 && hex; ++i) {
						const char c = text[start + i];
						const int  digit = c >= '0' && c <= '9' ? c - '0' : c >= 'A' && c <= 'F' ? c - 'A' + 10 : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
						hex = digit >= 0;
						code = (code << 4) | static_cast<std::uint32_t>(std::max(digit, 0));
					}
					if (hex) {
						codes.insert(code);
					}
				}
			}
			return codes;
		}
	}

	void Build()
	{
		if (!Settings::Get().iconSortingTags) {
			REX::INFO("IconSortingTags' icons off (bIconSortingTags = 0): no icon library made from its fonts");
			return;
		}
		const std::filesystem::path fonts("Data/Interface/fonts_en.gfx");
		std::error_code             ec;
		if (!std::filesystem::exists(fonts, ec)) {
			REX::WARN("IconSortingTags' icons: there is no loose {} (IconSortingTags' fonts), so no library of its icons; "
					  "the rules' other icons stand in",
				fonts.string());
			return;
		}
		const auto named = NamedIcons();
		if (named.empty()) {
			REX::INFO("IconSortingTags' icons: no rule file names one (StarUIInjector.IST_XXXX)");
			return;
		}
		std::ifstream             in(fonts, std::ios::binary);
		std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
		const auto                library = Generate(bytes, &named);
		if (library.swf.empty()) {
			REX::WARN("IconSortingTags' icons: {} {}; no library of its icons", fonts.string(), library.error);
			return;
		}
		const std::filesystem::path folder("Data/Interface/StarUIInjector");
		const auto                  target = folder / std::string(kLibraryFile);
		std::filesystem::create_directories(folder, ec);
		if (std::filesystem::exists(target, ec)) {
			std::ifstream             current(target, std::ios::binary);
			std::vector<std::uint8_t> old((std::istreambuf_iterator<char>(current)), std::istreambuf_iterator<char>());
			if (old == library.swf) {
				REX::INFO("IconSortingTags' icons: {} icons from {} ({}), library {} up to date", library.icons, fonts.string(), library.font,
					target.string());
				return;
			}
		}
		std::ofstream out(target, std::ios::binary | std::ios::trunc);
		out.write(reinterpret_cast<const char*>(library.swf.data()), static_cast<std::streamsize>(library.swf.size()));
		out.close();
		if (!out) {
			REX::ERROR("IconSortingTags' icons: could not write {}", target.string());
			return;
		}
		REX::INFO("IconSortingTags' icons: {} icons from {} ({}) written to {} ({} bytes)", library.icons, fonts.string(), library.font,
			target.string(), library.swf.size());
		if (library.icons < named.size()) {
			REX::WARN("IconSortingTags' icons: the rule files name {} icons, and its fonts have {} of them", named.size(), library.icons);
		}
	}
#endif
}
