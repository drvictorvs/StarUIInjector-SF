#include "SwfPatch.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <utility>

#include <zlib.h>

namespace SUII::SwfPatch
{
	namespace
	{
		struct Bad : std::runtime_error
		{
			using std::runtime_error::runtime_error;
		};

		// ------------------------------------------------------------------ reading and writing
		struct Reader
		{
			std::span<const std::uint8_t> data;
			std::size_t                   pos{ 0 };

			void need(std::size_t a_n) const
			{
				if (pos + a_n > data.size()) {
					throw Bad("unexpected end of data");
				}
			}
			std::uint8_t u8()
			{
				need(1);
				return data[pos++];
			}
			std::uint16_t u16()
			{
				need(2);
				const auto v = static_cast<std::uint16_t>(data[pos] | (data[pos + 1] << 8));
				pos += 2;
				return v;
			}
			std::uint32_t u32()
			{
				need(4);
				std::uint32_t v = 0;
				for (int i = 3; i >= 0; --i) {
					v = (v << 8) | data[pos + i];
				}
				pos += 4;
				return v;
			}
			std::uint32_t u30()  // the ABC's variable-length integers (u30, u32, s32 alike)
			{
				std::uint32_t v = 0;
				for (int shift = 0; shift < 35; shift += 7) {
					const auto b = u8();
					v |= static_cast<std::uint32_t>(b & 0x7F) << shift;
					if (!(b & 0x80)) {
						return v;
					}
				}
				throw Bad("bad variable-length integer");
			}
			std::int32_t s24()
			{
				need(3);
				std::int32_t v = data[pos] | (data[pos + 1] << 8) | (data[pos + 2] << 16);
				if (v & 0x800000) {
					v -= 0x1000000;
				}
				pos += 3;
				return v;
			}
			void skip(std::size_t a_n)
			{
				need(a_n);
				pos += a_n;
			}
		};

		void PutU30(std::vector<std::uint8_t>& a_out, std::uint32_t a_v)
		{
			do {
				std::uint8_t b = a_v & 0x7F;
				a_v >>= 7;
				if (a_v) {
					b |= 0x80;
				}
				a_out.push_back(b);
			} while (a_v);
		}

		void PutU32(std::vector<std::uint8_t>& a_out, std::uint32_t a_v)
		{
			for (int i = 0; i < 4; ++i) {
				a_out.push_back(static_cast<std::uint8_t>(a_v >> (8 * i)));
			}
		}

		void PutS24(std::uint8_t* a_at, std::int32_t a_v)
		{
			if (a_v < -0x800000 || a_v > 0x7FFFFF) {
				throw Bad("branch out of range");
			}
			const auto u = static_cast<std::uint32_t>(a_v);
			a_at[0] = static_cast<std::uint8_t>(u);
			a_at[1] = static_cast<std::uint8_t>(u >> 8);
			a_at[2] = static_cast<std::uint8_t>(u >> 16);
		}

		void Append(std::vector<std::uint8_t>& a_out, std::span<const std::uint8_t> a_bytes)
		{
			a_out.insert(a_out.end(), a_bytes.begin(), a_bytes.end());
		}

		// ------------------------------------------------------------------ the ABC
		struct Multiname
		{
			std::uint8_t  kind{ 0 };
			std::uint32_t name{ 0 };   // string index, 0 if none
			std::uint32_t nsset{ 0 };  // for Multiname / MultinameA
		};

		struct Trait
		{
			std::uint32_t name;
			std::uint8_t  kind;
			std::uint32_t index;  // method, class, slot...
		};

		struct Body
		{
			std::uint32_t method;
			std::size_t   start, end;          // the whole method_body_info
			std::size_t   codeStart, codeEnd;  // its code
			std::uint32_t maxStack, localCount, initScope, maxScope;
			std::uint32_t exceptionCount;
			std::size_t   afterExceptions;  // start of its traits
		};

		struct Abc
		{
			std::span<const std::uint8_t> bytes;
			std::vector<std::string_view> strings{ "" };
			std::vector<Multiname>        multinames{ Multiname{} };
			std::size_t                   stringCountAt{}, stringEntriesAt{}, stringsEnd{};
			std::size_t                   multinameCountAt{}, multinameEntriesAt{}, multinamesEnd{};
			std::vector<std::vector<Trait>> instanceTraits;
			std::vector<std::uint32_t>      instanceNames;
			std::vector<Body>               bodies;

			std::string_view Name(std::uint32_t a_mn) const
			{
				if (a_mn == 0 || a_mn >= multinames.size()) {
					return {};
				}
				const auto s = multinames[a_mn].name;
				return s < strings.size() ? strings[s] : std::string_view{};
			}
		};

		std::vector<Trait> ReadTraits(Reader& r)
		{
			std::vector<Trait> traits;
			const auto         n = r.u30();
			for (std::uint32_t i = 0; i < n; ++i) {
				Trait t{};
				t.name = r.u30();
				const auto kb = r.u8();
				t.kind = kb & 0x0F;
				switch (t.kind) {
				case 0:  // slot
				case 6:  // const
					{
						t.index = r.u30();  // slot id
						r.u30();            // type
						if (r.u30()) {
							r.u8();  // value kind
						}
						break;
					}
				case 1:  // method
				case 2:  // getter
				case 3:  // setter
					r.u30();
					t.index = r.u30();
					break;
				case 4:  // class
				case 5:  // function
					r.u30();
					t.index = r.u30();
					break;
				default:
					throw Bad("unknown trait kind");
				}
				if (kb & 0x40) {  // metadata
					const auto m = r.u30();
					for (std::uint32_t k = 0; k < m; ++k) {
						r.u30();
					}
				}
				traits.push_back(t);
			}
			return traits;
		}

		Abc ParseAbc(std::span<const std::uint8_t> a_bytes)
		{
			Abc    abc;
			Reader r{ a_bytes };
			abc.bytes = a_bytes;
			r.u16();
			r.u16();  // minor, major
			for (auto n = r.u30(); n > 1; --n) {
				r.u30();  // ints
			}
			for (auto n = r.u30(); n > 1; --n) {
				r.u30();  // uints
			}
			for (auto n = r.u30(); n > 1; --n) {
				r.skip(8);  // doubles
			}
			abc.stringCountAt = r.pos;
			const auto strings = r.u30();
			abc.stringEntriesAt = r.pos;
			for (std::uint32_t i = 1; i < strings; ++i) {
				const auto len = r.u30();
				r.need(len);
				abc.strings.emplace_back(reinterpret_cast<const char*>(a_bytes.data() + r.pos), len);
				r.pos += len;
			}
			abc.stringsEnd = r.pos;
			for (auto n = r.u30(); n > 1; --n) {
				r.u8();
				r.u30();  // namespaces
			}
			for (auto n = r.u30(); n > 1; --n) {
				for (auto k = r.u30(); k > 0; --k) {
					r.u30();  // namespace sets
				}
			}
			abc.multinameCountAt = r.pos;
			const auto multinames = r.u30();
			abc.multinameEntriesAt = r.pos;
			for (std::uint32_t i = 1; i < multinames; ++i) {
				Multiname m;
				m.kind = r.u8();
				switch (m.kind) {
				case 0x07:  // QName
				case 0x0D:
					r.u30();
					m.name = r.u30();
					break;
				case 0x0F:  // RTQName
				case 0x10:
					m.name = r.u30();
					break;
				case 0x11:  // RTQNameL
				case 0x12:
					break;
				case 0x09:  // Multiname
				case 0x0E:
					m.name = r.u30();
					m.nsset = r.u30();
					break;
				case 0x1B:  // MultinameL
				case 0x1C:
					r.u30();
					break;
				case 0x1D:  // TypeName
					{
						r.u30();
						for (auto k = r.u30(); k > 0; --k) {
							r.u30();
						}
						break;
					}
				default:
					throw Bad("unknown multiname kind");
				}
				abc.multinames.push_back(m);
			}
			abc.multinamesEnd = r.pos;
			const auto methods = r.u30();
			for (std::uint32_t i = 0; i < methods; ++i) {
				const auto params = r.u30();
				r.u30();  // return type
				for (std::uint32_t k = 0; k < params; ++k) {
					r.u30();
				}
				r.u30();  // name
				const auto flags = r.u8();
				if (flags & 0x08) {  // optional parameters
					for (auto k = r.u30(); k > 0; --k) {
						r.u30();
						r.u8();
					}
				}
				if (flags & 0x80) {  // parameter names
					for (std::uint32_t k = 0; k < params; ++k) {
						r.u30();
					}
				}
			}
			for (auto n = r.u30(); n > 0; --n) {  // metadata
				r.u30();
				for (auto k = r.u30(); k > 0; --k) {
					r.u30();
					r.u30();
				}
			}
			const auto classes = r.u30();
			for (std::uint32_t i = 0; i < classes; ++i) {
				abc.instanceNames.push_back(r.u30());
				r.u30();  // super
				const auto flags = r.u8();
				if (flags & 0x08) {
					r.u30();  // protected namespace
				}
				for (auto k = r.u30(); k > 0; --k) {
					r.u30();  // interfaces
				}
				r.u30();  // iinit
				abc.instanceTraits.push_back(ReadTraits(r));
			}
			for (std::uint32_t i = 0; i < classes; ++i) {
				r.u30();  // cinit
				ReadTraits(r);
			}
			for (auto n = r.u30(); n > 0; --n) {  // scripts
				r.u30();
				ReadTraits(r);
			}
			const auto bodies = r.u30();
			for (std::uint32_t i = 0; i < bodies; ++i) {
				Body b{};
				b.start = r.pos;
				b.method = r.u30();
				b.maxStack = r.u30();
				b.localCount = r.u30();
				b.initScope = r.u30();
				b.maxScope = r.u30();
				const auto length = r.u30();
				b.codeStart = r.pos;
				r.skip(length);
				b.codeEnd = r.pos;
				b.exceptionCount = r.u30();
				for (std::uint32_t k = 0; k < b.exceptionCount; ++k) {
					for (int j = 0; j < 5; ++j) {
						r.u30();
					}
				}
				b.afterExceptions = r.pos;
				ReadTraits(r);
				b.end = r.pos;
				abc.bodies.push_back(b);
			}
			return abc;
		}

		// ------------------------------------------------------------------ code
		// Operands per opcode: 0 none, u one u30, 2 two u30, b a byte, D debug (byte u30 byte u30),
		// j an s24 branch, L lookupswitch, . unknown.
		constexpr std::string_view kOperands =
			".000uuu0u0..jjjjjjjjjjjjjjjL0000"
			"00.0bu000000uuuu0u2..0000000000."
			"uuu222200u2.2.22000u.uu0uuu..uuu"
			"uuuu0uu.u.u.uuuu000000000......."
			"u00000u000......00u0u000........"
			"000000000000000000u00..........."
			"00uu0000........00000000........"
			"...............Duu..............";

		namespace Op
		{
			constexpr std::uint8_t kKill = 0x08, kJump = 0x10, kIfTrue = 0x11, kIfFalse = 0x12, kLookupSwitch = 0x1B;
			constexpr std::uint8_t kPushByte = 0x24, kDup = 0x2A, kCall = 0x41, kConstructProp = 0x4A, kFindPropStrict = 0x5D;
			constexpr std::uint8_t kSetProperty = 0x61, kGetLocal = 0x62, kSetLocal = 0x63, kGetGlobalScope = 0x64;
			constexpr std::uint8_t kGetProperty = 0x66, kConvertB = 0x76, kCoerce = 0x80, kNot = 0x96, kGetLocal3 = 0xD3;
		}

		struct Ins
		{
			std::size_t                offset{}, length{};
			std::uint8_t               op{};
			std::uint32_t              a{}, b{};      // first operands (u30 or byte)
			std::vector<std::int64_t> targets;        // branch targets (absolute), for j and L
			std::vector<std::size_t>   s24At;         // where each target's s24 sits (absolute)
		};

		std::vector<Ins> Decode(std::span<const std::uint8_t> a_code)
		{
			std::vector<Ins> list;
			Reader           r{ a_code };
			while (r.pos < a_code.size()) {
				Ins i;
				i.offset = r.pos;
				i.op = r.u8();
				switch (kOperands[i.op]) {
				case '0':
					break;
				case 'u':
					i.a = r.u30();
					break;
				case '2':
					i.a = r.u30();
					i.b = r.u30();
					break;
				case 'b':
					i.a = r.u8();
					break;
				case 'D':
					r.u8();
					r.u30();
					r.u8();
					r.u30();
					break;
				case 'j':
					{
						const auto at = r.pos;
						const auto off = r.s24();
						i.s24At.push_back(at);
						i.targets.push_back(static_cast<std::int64_t>(r.pos) + off);
						break;
					}
				case 'L':
					{
						const auto at = r.pos;
						i.s24At.push_back(at);
						i.targets.push_back(static_cast<std::int64_t>(i.offset) + r.s24());
						const auto cases = r.u30();
						for (std::uint32_t k = 0; k <= cases; ++k) {
							i.s24At.push_back(r.pos);
							i.targets.push_back(static_cast<std::int64_t>(i.offset) + r.s24());
						}
						break;
					}
				default:
					throw Bad("unknown opcode");
				}
				i.length = r.pos - i.offset;
				list.push_back(std::move(i));
			}
			return list;
		}

		// ------------------------------------------------------------------ the patch
		struct Patched
		{
			std::vector<std::uint8_t> abc;
			std::string               note;
		};

		std::optional<Patched> PatchAbc(std::span<const std::uint8_t> a_bytes, Outcome& a_outcome, std::string& a_message)
		{
			const Abc abc = ParseAbc(a_bytes);
			auto      fail = [&](Outcome a_o, std::string a_why) -> std::optional<Patched> {
                a_outcome = a_o;
                a_message = std::move(a_why);
                return std::nullopt;
			};

			// ItemParserFormId.parseItemEntries
			std::optional<std::uint32_t> method;
			for (std::size_t c = 0; c < abc.instanceNames.size() && !method; ++c) {
				if (abc.Name(abc.instanceNames[c]) != "ItemParserFormId") {
					continue;
				}
				for (const auto& t : abc.instanceTraits[c]) {
					if (t.kind == 1 && abc.Name(t.name) == "parseItemEntries") {
						method = t.index;
					}
				}
			}
			if (!method) {
				return fail(Outcome::kNotStarUI, "no ItemParserFormId.parseItemEntries");
			}
			const auto has = [&](const char* a_key) { return std::ranges::find(abc.strings, std::string_view{ a_key }) != abc.strings.end(); };
			if (has(kAskKey)) {
				return fail(Outcome::kAlreadyPatched, has(kFinishKey) ? "StarUI's parser already asks the plugin" :
				                                                         "StarUI's parser already asks the plugin for tags, but not for colors");
			}
			const auto bodyIt = std::ranges::find_if(abc.bodies, [&](const Body& b) { return b.method == *method; });
			if (bodyIt == abc.bodies.end()) {
				return fail(Outcome::kFailed, "parseItemEntries has no body");
			}
			const Body& body = *bodyIt;
			if (body.exceptionCount != 0) {
				return fail(Outcome::kFailed, "parseItemEntries has exception handlers");
			}
			const auto code = a_bytes.subspan(body.codeStart, body.codeEnd - body.codeStart);
			const auto list = Decode(code);
			const auto named = [&](const Ins& i, std::uint8_t op, std::string_view name) { return i.op == op && abc.Name(i.a) == name; };
			const auto local = [](const Ins& i, std::uint8_t op, std::uint32_t n) { return i.op == op && i.a == n; };

			// Anchor 1: findpropstrict ParsedItem; constructprop ParsedItem 0; coerce ParsedItem; setlocal 5
			std::vector<std::size_t> first;
			for (std::size_t k = 0; k + 4 < list.size(); ++k) {
				if (named(list[k], Op::kFindPropStrict, "ParsedItem") && named(list[k + 1], Op::kConstructProp, "ParsedItem") &&
					list[k + 1].b == 0 && named(list[k + 2], Op::kCoerce, "ParsedItem") && local(list[k + 3], Op::kSetLocal, 5)) {
					first.push_back(k + 4);
				}
			}
			// Anchor 2: getlocal 5; getproperty tag; not; iffalse; getlocal 4; getproperty iFilterFlag; pushbyte 2
			std::vector<std::size_t> check;
			for (std::size_t k = 0; k + 7 <= list.size(); ++k) {
				if (local(list[k], Op::kGetLocal, 5) && named(list[k + 1], Op::kGetProperty, "tag") && list[k + 2].op == Op::kNot &&
					list[k + 3].op == Op::kIfFalse && local(list[k + 4], Op::kGetLocal, 4) &&
					named(list[k + 5], Op::kGetProperty, "iFilterFlag") && list[k + 6].op == Op::kPushByte && list[k + 6].a == 2) {
					check.push_back(k);
				}
			}
			// Anchor 3, the tag's definition: getlocal 5; getproperty tag; iffalse; getlocal 5; getlocal_3;
			// getlocal 5; getproperty tag; getproperty [MultinameL]
			std::vector<std::size_t> define;
			for (std::size_t k = 0; k + 8 <= list.size(); ++k) {
				if (local(list[k], Op::kGetLocal, 5) && named(list[k + 1], Op::kGetProperty, "tag") && list[k + 2].op == Op::kIfFalse &&
					local(list[k + 3], Op::kGetLocal, 5) && list[k + 4].op == Op::kGetLocal3 && local(list[k + 5], Op::kGetLocal, 5) &&
					named(list[k + 6], Op::kGetProperty, "tag") && list[k + 7].op == Op::kGetProperty &&
					abc.multinames[list[k + 7].a].kind == 0x1B) {
					define.push_back(k);
				}
			}
			if (first.size() != 1 || check.size() != 1 || define.size() != 1) {
				return fail(Outcome::kFailed, "the parser's anchors aren't there once each (" + std::to_string(first.size()) + ", " +
				                                  std::to_string(check.size()) + ", " + std::to_string(define.size()) + ")");
			}
			const auto P = list[first[0]].offset;   // StarUI's branches start here
			const auto C = list[check[0]].offset;   // StarUI's check after its branches
			const auto T = list[define[0]].offset;  // where StarUI looks up the tag's definition
			if (!(P < C && C < T)) {
				return fail(Outcome::kFailed, "the parser's anchors are in an unexpected order");
			}
			const auto mnGetTag = list[check[0] + 1].a;
			std::optional<std::uint32_t> mnSetTag, mnId;
			std::size_t                  local6 = 0;
			for (const auto& i : list) {
				if (named(i, Op::kSetProperty, "tag")) {
					if (mnSetTag && *mnSetTag != i.a) {
						return fail(Outcome::kFailed, "parsed.tag is set through more than one name");
					}
					mnSetTag = i.a;
				}
				if (named(i, Op::kGetProperty, "uFormID")) {
					if (mnId && *mnId != i.a) {
						return fail(Outcome::kFailed, "entry.uFormID is read through more than one name");
					}
					mnId = i.a;
				}
				if ((i.op == Op::kGetLocal || i.op == Op::kSetLocal || i.op == Op::kKill) && i.a == 6) {
					++local6;
				}
				for (const auto t : i.targets) {
					if (t == static_cast<std::int64_t>(P)) {
						return fail(Outcome::kFailed, "a branch lands where the patch goes");
					}
				}
			}
			if (!mnSetTag || !mnId || abc.multinames[*mnId].kind != 0x09 || local6 != 3) {
				return fail(Outcome::kFailed, "the parser doesn't use parsed.tag, entry.uFormID and local 6 as expected");
			}
			if (abc.strings.size() < 2 || abc.multinames.size() < 2) {
				return fail(Outcome::kFailed, "empty constant pools");
			}

			// The new strings and multinames go at the end of their pools.
			const auto askString = static_cast<std::uint32_t>(abc.strings.size());
			const auto finishString = askString + 1;
			const auto askName = static_cast<std::uint32_t>(abc.multinames.size());
			const auto finishName = askName + 1;
			const auto nsset = abc.multinames[*mnId].nsset;

			// A block of inserted code. Its branches either stay inside it or go to StarUI's code;
			// their offsets are filled in once everything has its place.
			enum class To
			{
				kHere,      // an offset in this block
				kTarget,    // where a branch to StarUI's instruction at this (old) offset lands now
				kPosition,  // where StarUI's instruction at this (old) offset is now
			};
			struct Block
			{
				std::vector<std::uint8_t>                             code;
				std::vector<std::tuple<std::size_t, To, std::size_t>> branches;  // (s24 position, kind, offset)

				void op(std::uint8_t a_op) { code.push_back(a_op); }
				void opU(std::uint8_t a_op, std::uint32_t a_v)
				{
					code.push_back(a_op);
					PutU30(code, a_v);
				}
				std::size_t opJ(std::uint8_t a_op, To a_to, std::size_t a_offset = 0)
				{
					code.push_back(a_op);
					branches.emplace_back(code.size(), a_to, a_offset);
					code.insert(code.end(), { 0, 0, 0 });
					return branches.size() - 1;
				}
			};

			// At P:
			//     var ask = tagsToClass[kAskKey];          // local 6, StarUI's temporary
			//     if (ask) {
			//         parsed.tag = ask(entry.uFormID);
			//         if (parsed.tag) goto C;              // past StarUI's own branches
			//     }
			Block ask;
			ask.op(Op::kGetLocal3);
			ask.opU(Op::kGetProperty, askName);
			ask.op(Op::kDup);
			ask.opU(Op::kSetLocal, 6);
			ask.op(Op::kConvertB);
			const auto noAsk = ask.opJ(Op::kIfFalse, To::kHere);
			ask.opU(Op::kGetLocal, 5);         // parsed
			ask.opU(Op::kGetLocal, 6);         // parsed, ask
			ask.op(Op::kGetGlobalScope);       // parsed, ask, global
			ask.opU(Op::kGetLocal, 4);
			ask.opU(Op::kGetProperty, *mnId);  // parsed, ask, global, uFormID
			ask.opU(Op::kCall, 1);             // parsed, tag
			ask.opU(Op::kSetProperty, *mnSetTag);
			ask.opU(Op::kKill, 6);
			ask.opU(Op::kGetLocal, 5);
			ask.opU(Op::kGetProperty, mnGetTag);
			ask.op(Op::kConvertB);
			ask.opJ(Op::kIfTrue, To::kTarget, C);
			ask.opJ(Op::kJump, To::kPosition, P);
			std::get<2>(ask.branches[noAsk]) = ask.code.size();
			ask.opU(Op::kKill, 6);             // no function

			// At T, which every path to the tag's definition now goes through:
			//     var finish = tagsToClass[kFinishKey];    // local 6 again
			//     if (finish) {
			//         finish = finish(entry.uFormID, parsed.tag, tagsToClass, entry);
			//         if (finish) parsed.tag = finish;     // the item's own copy of its tag (icon, color)
			//     }
			Block color;
			color.op(Op::kGetLocal3);
			color.opU(Op::kGetProperty, finishName);
			color.op(Op::kDup);
			color.opU(Op::kSetLocal, 6);
			color.op(Op::kConvertB);
			const auto noColor = color.opJ(Op::kIfFalse, To::kHere);
			color.opU(Op::kGetLocal, 6);           // color
			color.op(Op::kGetGlobalScope);         // color, global
			color.opU(Op::kGetLocal, 4);
			color.opU(Op::kGetProperty, *mnId);    // color, global, uFormID
			color.opU(Op::kGetLocal, 5);
			color.opU(Op::kGetProperty, mnGetTag); // color, global, uFormID, tag
			color.op(Op::kGetLocal3);              // color, global, uFormID, tag, tagsToClass
			color.opU(Op::kGetLocal, 4);           // color, global, uFormID, tag, tagsToClass, entry
			color.opU(Op::kCall, 4);               // answer
			color.opU(Op::kSetLocal, 6);
			color.opU(Op::kGetLocal, 6);
			color.op(Op::kConvertB);
			const auto noAnswer = color.opJ(Op::kIfFalse, To::kHere);
			color.opU(Op::kGetLocal, 5);
			color.opU(Op::kGetLocal, 6);
			color.opU(Op::kSetProperty, *mnSetTag);
			std::get<2>(color.branches[noColor]) = color.code.size();
			std::get<2>(color.branches[noAnswer]) = color.code.size();
			color.opU(Op::kKill, 6);

			const auto L1 = static_cast<std::int64_t>(ask.code.size());
			const auto L2 = static_cast<std::int64_t>(color.code.size());
			const auto iP = static_cast<std::int64_t>(P);
			const auto iT = static_cast<std::int64_t>(T);
			// StarUI's instruction at an old offset, now (after the blocks inserted at or before it)...
			const auto position = [&](std::int64_t o) { return o + (o >= iP ? L1 : 0) + (o >= iT ? L2 : 0); };
			// ...and where a branch to it lands now: a branch to T runs the color block first.
			const auto target = [&](std::int64_t o) { return o + (o >= iP ? L1 : 0) + (o > iT ? L2 : 0); };

			std::vector<std::uint8_t> newCode;
			newCode.reserve(code.size() + ask.code.size() + color.code.size());
			newCode.insert(newCode.end(), code.begin(), code.begin() + static_cast<std::ptrdiff_t>(P));
			newCode.insert(newCode.end(), ask.code.begin(), ask.code.end());
			newCode.insert(newCode.end(), code.begin() + static_cast<std::ptrdiff_t>(P), code.begin() + static_cast<std::ptrdiff_t>(T));
			newCode.insert(newCode.end(), color.code.begin(), color.code.end());
			newCode.insert(newCode.end(), code.begin() + static_cast<std::ptrdiff_t>(T), code.end());

			for (const auto& [block, at] : { std::pair{ &ask, iP }, std::pair{ &color, iT + L1 } }) {
				for (const auto& [s24, to, offset] : block->branches) {
					const auto from = at + static_cast<std::int64_t>(s24) + 3;  // the end of the branch instruction
					const auto o = static_cast<std::int64_t>(offset);
					const auto dest = to == To::kHere ? at + o : to == To::kTarget ? target(o) : position(o);
					PutS24(newCode.data() + at + static_cast<std::int64_t>(s24), static_cast<std::int32_t>(dest - from));
				}
			}
			// StarUI's own branches, for the code that moved.
			// Offsets count from the end of the instruction (from its start for lookupswitch), and every
			// instruction keeps its size, so only where things sit changes.
			for (const auto& i : list) {
				const auto start = position(static_cast<std::int64_t>(i.offset));
				const auto base = i.op == Op::kLookupSwitch ? start : start + static_cast<std::int64_t>(i.length);
				for (std::size_t k = 0; k < i.targets.size(); ++k) {
					const auto at = start + static_cast<std::int64_t>(i.s24At[k] - i.offset);
					PutS24(newCode.data() + at, static_cast<std::int32_t>(target(i.targets[k]) - base));
				}
			}

			// The method body, rebuilt.
			std::vector<std::uint8_t> newBody;
			PutU30(newBody, body.method);
			PutU30(newBody, std::max<std::uint32_t>(body.maxStack, 6) + 1);
			PutU30(newBody, body.localCount);
			PutU30(newBody, body.initScope);
			PutU30(newBody, body.maxScope);
			PutU30(newBody, static_cast<std::uint32_t>(newCode.size()));
			Append(newBody, newCode);
			PutU30(newBody, 0);  // exceptions
			Append(newBody, a_bytes.subspan(body.afterExceptions, body.end - body.afterExceptions));

			// The ABC, rebuilt around the new pool entries and body.
			const auto putString = [](std::vector<std::uint8_t>& a_out, const char* a_text) {
				PutU30(a_out, static_cast<std::uint32_t>(std::strlen(a_text)));
				Append(a_out, std::span(reinterpret_cast<const std::uint8_t*>(a_text), std::strlen(a_text)));
			};
			const auto                bytes = a_bytes;
			std::vector<std::uint8_t> out;
			out.reserve(bytes.size() + newCode.size() - code.size() + 128);
			Append(out, bytes.subspan(0, abc.stringCountAt));
			PutU30(out, finishString + 1);
			Append(out, bytes.subspan(abc.stringEntriesAt, abc.stringsEnd - abc.stringEntriesAt));
			putString(out, kAskKey);
			putString(out, kFinishKey);
			Append(out, bytes.subspan(abc.stringsEnd, abc.multinameCountAt - abc.stringsEnd));
			PutU30(out, finishName + 1);
			Append(out, bytes.subspan(abc.multinameEntriesAt, abc.multinamesEnd - abc.multinameEntriesAt));
			for (const auto key : { askString, finishString }) {
				out.push_back(0x09);  // Multiname: the key in uFormID's namespace set
				PutU30(out, key);
				PutU30(out, nsset);
			}
			Append(out, bytes.subspan(abc.multinamesEnd, body.start - abc.multinamesEnd));
			Append(out, newBody);
			Append(out, bytes.subspan(body.end));
			return Patched{ std::move(out), "parseItemEntries: " + std::to_string(L1) + " bytes inserted at offset " + std::to_string(P) +
			                                    ", " + std::to_string(L2) + " at " + std::to_string(T) };
		}

		// ------------------------------------------------------------------ the SWF
		std::vector<std::uint8_t> Inflate(std::span<const std::uint8_t> a_swf)
		{
			Reader r{ a_swf };
			r.skip(4);
			const auto length = r.u32();
			if (length < 8 || length > (256u << 20)) {
				throw Bad("unlikely movie length");
			}
			std::vector<std::uint8_t> movie(length);
			std::memcpy(movie.data(), a_swf.data(), 8);
			if (a_swf[0] == 'F' || a_swf[0] == 'G') {  // FWS, or Scaleform's GFX: not compressed
				if (a_swf.size() < length) {
					throw Bad("movie shorter than its header says");
				}
				std::memcpy(movie.data() + 8, a_swf.data() + 8, length - 8);
				return movie;
			}
			uLongf size = length - 8;
			if (uncompress(movie.data() + 8, &size, a_swf.data() + 8, static_cast<uLong>(a_swf.size() - 8)) != Z_OK || size != length - 8) {
				throw Bad("couldn't unpack the movie");
			}
			return movie;
		}
	}

	Result PatchStarUIParser(std::span<const std::uint8_t> a_swf)
	{
		Result result;
		try {
			// FWS/CWS, or Scaleform's own GFX/CFX (StarUI HUD's movies), the same format under another name.
			const bool swf = a_swf.size() >= 8 && a_swf[1] == 'W' && a_swf[2] == 'S' && (a_swf[0] == 'F' || a_swf[0] == 'C');
			const bool gfx = a_swf.size() >= 8 && a_swf[1] == 'F' && a_swf[2] == 'X' && (a_swf[0] == 'G' || a_swf[0] == 'C');
			if (!swf && !gfx) {
				result.outcome = Outcome::kNotStarUI;
				result.message = a_swf.size() >= 3 && a_swf[0] == 'Z' ? "LZMA movie, not handled" : "not a movie";
				return result;
			}
			const auto movie = Inflate(a_swf);
			Reader     r{ movie };
			r.pos = 8;
			const auto nbits = r.u8() >> 3;
			r.pos = 8 + (5 + 4 * nbits + 7) / 8;
			r.skip(4);  // frame rate, frame count

			struct Tag
			{
				std::uint16_t code;
				std::size_t   start, dataStart, end;
			};
			std::vector<Tag> tags;
			while (r.pos < movie.size()) {
				Tag t{};
				t.start = r.pos;
				const auto h = r.u16();
				t.code = h >> 6;
				std::size_t len = h & 0x3F;
				if (len == 0x3F) {
					len = r.u32();
				}
				t.dataStart = r.pos;
				r.skip(len);
				t.end = r.pos;
				tags.push_back(t);
				if (t.code == 0) {
					break;
				}
			}
			std::vector<std::size_t> abcs;
			for (std::size_t i = 0; i < tags.size(); ++i) {
				if (tags[i].code == 82) {
					abcs.push_back(i);
				}
			}
			if (abcs.empty()) {
				result.outcome = Outcome::kNotStarUI;
				result.message = "no ActionScript 3 code";
				return result;
			}

			std::string message;
			Outcome     outcome = Outcome::kNotStarUI;
			for (const auto index : abcs) {
				const auto& tag = tags[index];
				Reader      tr{ std::span(movie).subspan(tag.dataStart, tag.end - tag.dataStart) };
				tr.u32();  // flags
				while (tr.u8() != 0) {
				}
				const auto nameEnd = tr.pos;
				Outcome    o = Outcome::kNotStarUI;
				auto       patched = PatchAbc(tr.data.subspan(nameEnd), o, message);
				if (!patched) {
					if (o != Outcome::kNotStarUI) {
						result.outcome = o;
						result.message = message;
						return result;
					}
					continue;
				}
				// The movie, with this DoABC tag replaced.
				std::vector<std::uint8_t> data(movie.begin() + static_cast<std::ptrdiff_t>(tag.dataStart),
					movie.begin() + static_cast<std::ptrdiff_t>(tag.dataStart + nameEnd));
				Append(data, patched->abc);
				std::vector<std::uint8_t> out;
				out.reserve(movie.size() + 256);
				out.insert(out.end(), { static_cast<std::uint8_t>(gfx ? 'G' : 'F'), movie[1], movie[2], movie[3], 0, 0, 0, 0 });
				Append(out, std::span(movie).subspan(8, tag.start - 8));
				const std::uint16_t h = (82 << 6) | 0x3F;
				out.push_back(static_cast<std::uint8_t>(h));
				out.push_back(static_cast<std::uint8_t>(h >> 8));
				PutU32(out, static_cast<std::uint32_t>(data.size()));
				Append(out, data);
				Append(out, std::span(movie).subspan(tag.end));
				const auto total = static_cast<std::uint32_t>(out.size());
				std::memcpy(out.data() + 4, &total, 4);  // little-endian on x64
				// Compressed again (CWS, CFX), like StarUI Inventory's movies; an uncompressed GFX (StarUI HUD's)
				// stays uncompressed.
				uLongf                    packedSize = compressBound(static_cast<uLong>(out.size() - 8));
				std::vector<std::uint8_t> packed(8 + packedSize);
				if ((!gfx || a_swf[0] == 'C') &&
					compress2(packed.data() + 8, &packedSize, out.data() + 8, static_cast<uLong>(out.size() - 8), Z_DEFAULT_COMPRESSION) == Z_OK) {
					std::memcpy(packed.data(), out.data(), 8);
					packed[0] = 'C';
					packed.resize(8 + packedSize);
					out = std::move(packed);
				}
				result.outcome = Outcome::kPatched;
				result.swf = std::move(out);
				result.message = patched->note;
				return result;
			}
			result.outcome = outcome;
			result.message = message.empty() ? "no StarUI parser" : message;
		} catch (const std::exception& e) {
			result.outcome = Outcome::kFailed;
			result.message = e.what();
			result.swf.clear();
		}
		return result;
	}
}
