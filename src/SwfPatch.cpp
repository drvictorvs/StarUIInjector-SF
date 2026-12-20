#include "SwfPatch.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include <unordered_map>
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
			std::uint32_t ns{ 0 };     // for QName / QNameA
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
					m.ns = r.u30();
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
			constexpr std::uint8_t kKill = 0x08, kJump = 0x10, kIfTrue = 0x11, kIfFalse = 0x12, kIfStrictEq = 0x19, kLookupSwitch = 0x1B;
			constexpr std::uint8_t kPushByte = 0x24, kPop = 0x29, kDup = 0x2A, kSwap = 0x2B, kCall = 0x41, kConstructProp = 0x4A;
			constexpr std::uint8_t kCallPropVoid = 0x4F, kFindPropStrict = 0x5D, kGetLex = 0x60, kSetProperty = 0x61, kGetLocal = 0x62;
			constexpr std::uint8_t kSetLocal = 0x63, kGetGlobalScope = 0x64, kGetProperty = 0x66, kConvertB = 0x76, kCoerce = 0x80;
			constexpr std::uint8_t kAsTypeLate = 0x87, kNot = 0x96, kGetLocal1 = 0xD1, kGetLocal3 = 0xD3;
			constexpr std::uint8_t kCallProperty = 0x46, kHasNext2 = 0x32, kIncLocal = 0x92, kDecLocal = 0x94, kIncLocalI = 0xC2;
			constexpr std::uint8_t kDecLocalI = 0xC3, kGetLocal0 = 0xD0, kSetLocal0 = 0xD4, kSetLocal3 = 0xD7;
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

		// The local an instruction reads (getlocal, getlocal_0..3) or sets (setlocal, setlocal_0..3), and
		// whether it changes a local in any way.
		std::optional<std::uint32_t> ReadsLocal(const Ins& a_i)
		{
			if (a_i.op == Op::kGetLocal) {
				return a_i.a;
			}
			if (a_i.op >= Op::kGetLocal0 && a_i.op <= Op::kGetLocal3) {
				return static_cast<std::uint32_t>(a_i.op - Op::kGetLocal0);
			}
			return std::nullopt;
		}

		std::optional<std::uint32_t> SetsLocal(const Ins& a_i)
		{
			if (a_i.op == Op::kSetLocal) {
				return a_i.a;
			}
			if (a_i.op >= Op::kSetLocal0 && a_i.op <= Op::kSetLocal3) {
				return static_cast<std::uint32_t>(a_i.op - Op::kSetLocal0);
			}
			return std::nullopt;
		}

		bool WritesLocal(const Ins& a_i, std::uint32_t a_local)
		{
			if (const auto set = SetsLocal(a_i)) {
				return *set == a_local;
			}
			switch (a_i.op) {
			case Op::kKill:
			case Op::kIncLocal:
			case Op::kDecLocal:
			case Op::kIncLocalI:
			case Op::kDecLocalI:
				return a_i.a == a_local;
			case Op::kHasNext2:
				return a_i.a == a_local || a_i.b == a_local;
			default:
				return false;
			}
		}

		// ------------------------------------------------------------------ splicing code
		// A block of inserted code. Its branches either stay inside it or go to StarUI's code; their
		// offsets are filled in once everything has its place.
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
			void opUU(std::uint8_t a_op, std::uint32_t a_v, std::uint32_t a_w)
			{
				code.push_back(a_op);
				PutU30(code, a_v);
				PutU30(code, a_w);
			}
			std::size_t opJ(std::uint8_t a_op, To a_to, std::size_t a_offset = 0)
			{
				code.push_back(a_op);
				branches.emplace_back(code.size(), a_to, a_offset);
				code.insert(code.end(), { 0, 0, 0 });
				return branches.size() - 1;
			}
			void land(std::size_t a_branch) { std::get<2>(branches[a_branch]) = code.size(); }  // a kHere branch: here
		};

		// A block put in a method's code at an old offset, in place of a_removed bytes of it (0: put
		// before the instruction there). A branch of StarUI's to that offset runs the block first.
		struct Edit
		{
			std::size_t at{};
			std::size_t removed{};
			Block       block;
		};

		// The method's code with the edits made (sorted by offset, not overlapping) and every branch,
		// StarUI's and the blocks', pointing where it should.
		std::vector<std::uint8_t> Splice(std::span<const std::uint8_t> a_code, const std::vector<Ins>& a_list, const std::vector<Edit>& a_edits)
		{
			const auto grow = [](const Edit& e) { return static_cast<std::int64_t>(e.block.code.size()) - static_cast<std::int64_t>(e.removed); };
			// Inside a removed range (past its start): gone.
			const auto removed = [&](std::int64_t o) {
				return std::ranges::any_of(a_edits, [&](const Edit& e) {
					return e.removed && o > static_cast<std::int64_t>(e.at) && o < static_cast<std::int64_t>(e.at + e.removed);
				});
			};
			// Where a branch to StarUI's old offset lands now: on the block put there, if any.
			const auto target = [&](std::int64_t o) {
				if (removed(o)) {
					throw Bad("a branch lands inside code the patch replaces");
				}
				std::int64_t at = o;
				for (const auto& e : a_edits) {
					if (static_cast<std::int64_t>(e.at) < o) {
						at += grow(e);
					}
				}
				return at;
			};
			// Where StarUI's instruction at an old offset is now: after a block put before it.
			const auto position = [&](std::int64_t o) {
				std::int64_t at = target(o);
				for (const auto& e : a_edits) {
					if (static_cast<std::int64_t>(e.at) == o && e.removed == 0) {
						at += static_cast<std::int64_t>(e.block.code.size());
					}
				}
				return at;
			};

			std::vector<std::uint8_t> out;
			std::size_t               cursor = 0;
			for (const auto& e : a_edits) {
				if (e.at < cursor || e.at + e.removed > a_code.size()) {
					throw Bad("edits out of order");
				}
				out.insert(out.end(), a_code.begin() + static_cast<std::ptrdiff_t>(cursor), a_code.begin() + static_cast<std::ptrdiff_t>(e.at));
				Append(out, e.block.code);
				cursor = e.at + e.removed;
			}
			out.insert(out.end(), a_code.begin() + static_cast<std::ptrdiff_t>(cursor), a_code.end());

			for (const auto& e : a_edits) {
				const auto start = target(static_cast<std::int64_t>(e.at));
				for (const auto& [s24, to, offset] : e.block.branches) {
					const auto from = start + static_cast<std::int64_t>(s24) + 3;  // the end of the branch instruction
					const auto o = static_cast<std::int64_t>(offset);
					const auto dest = to == To::kHere ? start + o : to == To::kTarget ? target(o) : position(o);
					PutS24(out.data() + start + static_cast<std::int64_t>(s24), static_cast<std::int32_t>(dest - from));
				}
			}
			// StarUI's own branches, for the code that moved. Offsets count from the end of the
			// instruction (from its start for lookupswitch), and every instruction keeps its size, so
			// only where things sit changes.
			for (const auto& i : a_list) {
				const auto o = static_cast<std::int64_t>(i.offset);
				if (removed(o) || std::ranges::any_of(a_edits, [&](const Edit& e) { return e.removed && e.at == i.offset; })) {
					continue;  // replaced (checked to hold no branch)
				}
				const auto start = position(o);
				const auto base = i.op == Op::kLookupSwitch ? start : start + static_cast<std::int64_t>(i.length);
				for (std::size_t k = 0; k < i.targets.size(); ++k) {
					const auto at = start + static_cast<std::int64_t>(i.s24At[k] - i.offset);
					PutS24(out.data() + at, static_cast<std::int32_t>(target(i.targets[k]) - base));
				}
			}
			return out;
		}

		// A method body with new code (and no exception handlers, which the patch never touches).
		std::vector<std::uint8_t> Rebuild(std::span<const std::uint8_t> a_abc, const Body& a_body, std::span<const std::uint8_t> a_code,
			std::uint32_t a_maxStack, std::uint32_t a_localCount)
		{
			std::vector<std::uint8_t> out;
			PutU30(out, a_body.method);
			PutU30(out, a_maxStack);
			PutU30(out, a_localCount);
			PutU30(out, a_body.initScope);
			PutU30(out, a_body.maxScope);
			PutU30(out, static_cast<std::uint32_t>(a_code.size()));
			Append(out, a_code);
			PutU30(out, 0);  // exceptions
			Append(out, a_abc.subspan(a_body.afterExceptions, a_body.end - a_body.afterExceptions));
			return out;
		}

		// ------------------------------------------------------------------ the patch
		struct Patched
		{
			std::vector<std::uint8_t> abc;
			std::string               note;
			std::uint32_t             rows{ 0 };   // row methods patched
			std::uint32_t             items{ 0 };  // single-item icon calls patched
		};

		std::optional<Patched> PatchAbc(std::span<const std::uint8_t> a_bytes, Outcome& a_outcome, std::string& a_message)
		{
			const Abc abc = ParseAbc(a_bytes);
			auto      fail = [&](Outcome a_o, std::string a_why) -> std::optional<Patched> {
                a_outcome = a_o;
                a_message = std::move(a_why);
                return std::nullopt;
			};

			// Class.method for each instance method, for the log.
			std::unordered_map<std::uint32_t, std::string> methodNames;
			std::optional<std::uint32_t>                   method;  // ItemParserFormId.parseItemEntries
			for (std::size_t c = 0; c < abc.instanceNames.size(); ++c) {
				for (const auto& t : abc.instanceTraits[c]) {
					if (t.kind == 1) {
						methodNames.try_emplace(t.index, std::string(abc.Name(abc.instanceNames[c])) + "." + std::string(abc.Name(t.name)));
						if (abc.Name(abc.instanceNames[c]) == "ItemParserFormId" && abc.Name(t.name) == "parseItemEntries") {
							method = t.index;
						}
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
					first.push_back(k);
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
			// The table: getlex FormTags; getproperty tagsToClass
			std::vector<std::size_t> table;
			for (std::size_t k = 0; k + 1 < list.size(); ++k) {
				if (named(list[k], Op::kGetLex, "FormTags") && named(list[k + 1], Op::kGetProperty, "tagsToClass")) {
					table.push_back(k);
				}
			}
			if (first.size() != 1 || check.size() != 1 || define.size() != 1 || table.size() != 1) {
				return fail(Outcome::kFailed, "the parser's anchors aren't there once each (" + std::to_string(first.size()) + ", " +
				                                  std::to_string(check.size()) + ", " + std::to_string(define.size()) + ", " +
				                                  std::to_string(table.size()) + ")");
			}
			const auto P = list[first[0] + 4].offset;  // StarUI's branches start here
			const auto C = list[check[0]].offset;      // StarUI's check after its branches
			const auto T = list[define[0]].offset;     // where StarUI looks up the tag's definition
			if (!(P < C && C < T)) {
				return fail(Outcome::kFailed, "the parser's anchors are in an unexpected order");
			}
			const auto mnGetTag = list[check[0] + 1].a;
			const auto mnFindParsed = list[first[0]].a, mnNewParsed = list[first[0] + 1].a;
			const auto mnDynamic = list[define[0] + 7].a;  // [MultinameL]: table[tag]
			const auto mnFormTags = list[table[0]].a, mnTagsToClass = list[table[0] + 1].a;
			std::optional<std::uint32_t> mnSetTag, mnSetTagDef, mnId;
			std::size_t                  local6 = 0;
			for (const auto& i : list) {
				for (const auto& [want, name] : { std::pair{ &mnSetTag, "tag" }, std::pair{ &mnSetTagDef, "tagDef" } }) {
					if (named(i, Op::kSetProperty, name)) {
						if (*want && **want != i.a) {
							return fail(Outcome::kFailed, std::string("parsed.") + name + " is set through more than one name");
						}
						*want = i.a;
					}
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
			if (!mnSetTag || !mnSetTagDef || !mnId || abc.multinames[*mnId].kind != 0x09 || local6 != 3) {
				return fail(Outcome::kFailed, "the parser doesn't use parsed.tag, parsed.tagDef, entry.uFormID and local 6 as expected");
			}
			if (abc.strings.size() < 2 || abc.multinames.size() < 2) {
				return fail(Outcome::kFailed, "empty constant pools");
			}

			// The new strings and multinames go at the end of their pools.
			const char* const newStrings[]{ kAskKey, kFinishKey, kIconTagKey, kIconKey, kItemKey };
			const auto        stringOf = [&](const char* a_key) {
                return static_cast<std::uint32_t>(abc.strings.size() + (std::ranges::find(newStrings, a_key) - std::begin(newStrings)));
			};
			std::vector<Multiname> newNames;
			const auto             nameOf = [&](const Multiname& a_like, const char* a_key) {
                Multiname m = a_like;
                m.name = stringOf(a_key);
                const auto it = std::ranges::find_if(newNames, [&](const Multiname& n) {
                    return n.kind == m.kind && n.name == m.name && n.ns == m.ns && n.nsset == m.nsset;
                });
                if (it != newNames.end()) {
                    return static_cast<std::uint32_t>(abc.multinames.size() + (it - newNames.begin()));
                }
                newNames.push_back(m);
                return static_cast<std::uint32_t>(abc.multinames.size() + newNames.size() - 1);
			};
			const auto& dynamic = abc.multinames[*mnId];  // the keys go in uFormID's namespace set
			const auto  askName = nameOf(dynamic, kAskKey);
			const auto  finishName = nameOf(dynamic, kFinishKey);

			// StarUI's rows: InvItemColed.updateCols (the menus), LootListEntry.updateCols (StarUI HUD's
			// loot list). Each draws its item's icon with
			//     tagHolder.setTagIcon(entry._starUIParsed as ParsedItem)
			// and is made to draw it from the item's own icon tag instead, when the plugin gave it one:
			//     var t = entry[kIconTagKey];
			//     var p = entry._starUIParsed;
			//     if (t) {
			//         p = entry[kIconKey];                       // made once, again when t changes
			//         if (!p || p.tag !== t) {
			//             p = new ParsedItem(); p.tag = t; p.tagDef = FormTags.tagsToClass[t];
			//             entry[kIconKey] = p;
			//         }
			//     }
			//     tagHolder.setTagIcon(p as ParsedItem)
			// The item keeps its tag (_starUIParsed.tag), by which StarUI groups and filters its
			// sidebar: only its icon changes.
			//
			// StarUI HUD's single item (the item under the crosshair): its tag label (TagLabel.setItemData)
			// and item card (ModRollItemCard.eventApplyData) parse the game's item data by name, then
			// draw the icon:
			//     parsed = itemParser.parseItem(data);           // data: a local, or a local's property
			//     ...
			//     holder.setTagIcon(parsed);
			// and are made to ask the plugin for the item's icon tag first:
			//     var f = FormTags.tagsToClass[kItemKey];          // a new local
			//     var p = parsed;
			//     if (f) {
			//         f = f(data, parsed, FormTags.tagsToClass);
			//         if (f) { p = new ParsedItem(); p.tag = f; p.tagDef = FormTags.tagsToClass[f]; }
			//     }
			//     holder.setTagIcon(p);
			// parsed keeps StarUI's tag, which StarUI HUD reads for other things ("junk" dims the label,
			// "mine" guards against picking one up by accident): only the icon changes.
			struct Row
			{
				std::size_t               body;
				std::vector<std::uint8_t> bytes;
			};
			std::vector<Row> rows;
			std::string      rowNames, itemNames;
			std::uint32_t    rowCount = 0, itemCount = 0;
			const auto       itemName = nameOf(dynamic, kItemKey);
			for (std::size_t b = 0; b < abc.bodies.size(); ++b) {
				const auto& rowBody = abc.bodies[b];
				if (rowBody.method == *method || rowBody.exceptionCount != 0) {
					continue;
				}
				const auto       rowCode = a_bytes.subspan(rowBody.codeStart, rowBody.codeEnd - rowBody.codeStart);
				std::vector<Ins> rowList;
				try {
					rowList = Decode(rowCode);
				} catch (const Bad&) {
					continue;  // not a row; whatever it holds
				}
				std::vector<Edit> edits;
				for (std::size_t k = 0; k + 5 <= rowList.size(); ++k) {
					if (rowList[k].op != Op::kGetLocal1 || !named(rowList[k + 1], Op::kGetProperty, "_starUIParsed") ||
						!named(rowList[k + 2], Op::kGetLex, "ParsedItem") || rowList[k + 3].op != Op::kAsTypeLate ||
						!named(rowList[k + 4], Op::kCallPropVoid, "setTagIcon") || rowList[k + 4].b != 1) {
						continue;
					}
					const auto& parsedName = abc.multinames[rowList[k + 1].a];
					if (parsedName.kind != 0x07 && parsedName.kind != 0x09) {
						continue;
					}
					const auto iconTagName = nameOf(parsedName, kIconTagKey);
					const auto iconName = nameOf(parsedName, kIconKey);
					const auto t = rowBody.localCount;  // a new local for the tag
					Block      r;
					r.op(Op::kGetLocal1);
					r.opU(Op::kGetProperty, iconTagName);  // t
					r.op(Op::kDup);
					const auto plain = r.opJ(Op::kIfFalse, To::kHere);
					r.opU(Op::kSetLocal, t);
					r.op(Op::kGetLocal1);
					r.opU(Op::kGetProperty, iconName);  // p
					r.op(Op::kDup);
					const auto make1 = r.opJ(Op::kIfFalse, To::kHere);
					r.op(Op::kDup);
					r.opU(Op::kGetProperty, mnGetTag);  // p, p.tag
					r.opU(Op::kGetLocal, t);            // p, p.tag, t
					const auto done1 = r.opJ(Op::kIfStrictEq, To::kHere);
					r.land(make1);
					r.op(Op::kPop);
					r.opU(Op::kFindPropStrict, mnFindParsed);
					r.opUU(Op::kConstructProp, mnNewParsed, 0);  // p
					r.op(Op::kDup);
					r.opU(Op::kGetLocal, t);
					r.opU(Op::kSetProperty, *mnSetTag);  // p
					r.op(Op::kDup);
					r.opU(Op::kGetLex, mnFormTags);
					r.opU(Op::kGetProperty, mnTagsToClass);
					r.opU(Op::kGetLocal, t);
					r.opU(Op::kGetProperty, mnDynamic);     // p, p, table[t]
					r.opU(Op::kSetProperty, *mnSetTagDef);  // p
					r.op(Op::kDup);
					r.op(Op::kGetLocal1);
					r.op(Op::kSwap);
					r.opU(Op::kSetProperty, iconName);  // p
					const auto done2 = r.opJ(Op::kJump, To::kHere);
					r.land(plain);
					r.op(Op::kPop);
					r.op(Op::kGetLocal1);
					r.opU(Op::kGetProperty, rowList[k + 1].a);  // entry._starUIParsed
					r.land(done1);
					r.land(done2);
					// The two instructions it replaces must not be branched to past their start.
					const auto inside = static_cast<std::int64_t>(rowList[k + 1].offset);
					if (std::ranges::any_of(rowList, [&](const Ins& i) { return std::ranges::find(i.targets, inside) != i.targets.end(); })) {
						continue;
					}
					edits.push_back({ rowList[k].offset, rowList[k + 2].offset - rowList[k].offset, std::move(r) });
				}
				const auto rowEdits = edits.size();

				// The single item's sites.
				const auto        x = rowBody.localCount + (rowEdits ? 1 : 0);  // a new local for f
				std::vector<bool> taken(rowList.size(), false);
				for (std::size_t k = 1; k + 2 < rowList.size(); ++k) {
					const auto n = SetsLocal(rowList[k + 2]);
					if (!named(rowList[k], Op::kCallProperty, "parseItem") || rowList[k].b != 1 ||
						!named(rowList[k + 1], Op::kCoerce, "ParsedItem") || !n) {
						continue;
					}
					// The data: a local, then plain properties of it.
					auto d = k;
					while (d > 0 && rowList[d - 1].op == Op::kGetProperty &&
						   (abc.multinames[rowList[d - 1].a].kind == 0x07 || abc.multinames[rowList[d - 1].a].kind == 0x09)) {
						--d;
					}
					if (d == 0 || !ReadsLocal(rowList[d - 1])) {
						continue;
					}
					--d;
					const auto base = *ReadsLocal(rowList[d]);
					// The local must hold the same object wherever the data is read again.
					if (base == *n || std::any_of(rowList.begin() + static_cast<std::ptrdiff_t>(d), rowList.end(),
										  [&](const Ins& i) { return WritesLocal(i, base); })) {
						continue;
					}
					const auto data = rowCode.subspan(rowList[d].offset, rowList[k].offset - rowList[d].offset);
					for (auto m = k + 3; m + 1 < rowList.size(); ++m) {
						if (WritesLocal(rowList[m], *n)) {
							break;  // parsed is something else from here on
						}
						if (ReadsLocal(rowList[m]) != n || !named(rowList[m + 1], Op::kCallPropVoid, "setTagIcon") || rowList[m + 1].b != 1 ||
							taken[m]) {
							continue;
						}
						const auto parsedAt = rowCode.subspan(rowList[m].offset, rowList[m].length);  // getlocal n
						Block      r;
						r.opU(Op::kGetLex, mnFormTags);
						r.opU(Op::kGetProperty, mnTagsToClass);
						r.opU(Op::kGetProperty, itemName);  // f
						r.op(Op::kDup);
						r.opU(Op::kSetLocal, x);
						r.op(Op::kConvertB);
						const auto noFunction = r.opJ(Op::kIfFalse, To::kHere);
						r.opU(Op::kGetLocal, x);
						r.op(Op::kGetGlobalScope);
						Append(r.code, data);      // f, global, data
						Append(r.code, parsedAt);  // f, global, data, parsed
						r.opU(Op::kGetLex, mnFormTags);
						r.opU(Op::kGetProperty, mnTagsToClass);
						r.opU(Op::kCall, 3);  // the icon tag
						r.op(Op::kDup);
						r.opU(Op::kSetLocal, x);
						r.op(Op::kConvertB);
						const auto noAnswer = r.opJ(Op::kIfFalse, To::kHere);
						r.opU(Op::kFindPropStrict, mnFindParsed);
						r.opUU(Op::kConstructProp, mnNewParsed, 0);  // p
						r.op(Op::kDup);
						r.opU(Op::kGetLocal, x);
						r.opU(Op::kSetProperty, *mnSetTag);
						r.op(Op::kDup);
						r.opU(Op::kGetLex, mnFormTags);
						r.opU(Op::kGetProperty, mnTagsToClass);
						r.opU(Op::kGetLocal, x);
						r.opU(Op::kGetProperty, mnDynamic);
						r.opU(Op::kSetProperty, *mnSetTagDef);  // p
						const auto done = r.opJ(Op::kJump, To::kHere);
						r.land(noFunction);
						r.land(noAnswer);
						Append(r.code, parsedAt);  // parsed
						r.land(done);
						taken[m] = true;
						edits.push_back({ rowList[m].offset, rowList[m].length, std::move(r) });
					}
				}
				const auto itemEdits = edits.size() - rowEdits;
				if (edits.empty()) {
					continue;
				}
				std::ranges::sort(edits, {}, &Edit::at);
				try {
					const auto spliced = Splice(rowCode, rowList, edits);
					const auto stack = std::max<std::uint32_t>(rowBody.maxStack, 2) + (itemEdits ? 5 : 4);
					const auto locals = rowBody.localCount + (rowEdits ? 1 : 0) + (itemEdits ? 1 : 0);
					rows.push_back({ b, Rebuild(a_bytes, rowBody, spliced, stack, locals) });
				} catch (const Bad&) {
					continue;
				}
				const auto found = methodNames.find(rowBody.method);
				const auto name = found != methodNames.end() ? found->second : "method " + std::to_string(rowBody.method);
				if (rowEdits) {
					rowNames += (rowNames.empty() ? "" : ", ") + name;
					++rowCount;
				}
				if (itemEdits) {
					itemNames += (itemNames.empty() ? "" : ", ") + name;
					itemCount += static_cast<std::uint32_t>(itemEdits);
				}
			}
			const bool iconRows = rowCount > 0;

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
			ask.land(noAsk);
			ask.opU(Op::kKill, 6);  // no function

			// At T, which every path to the tag's definition now goes through:
			//     var finish = tagsToClass[kFinishKey];    // local 6 again
			//     if (finish) {
			// with the rows patched (the item keeps its tag; its rows show its own icon tag, unless the
			// plugin, given parsed, has put the copy in the tag's place itself):
			//         entry[kIconTagKey] = finish(entry.uFormID, parsed.tag, tagsToClass, entry, parsed);
			// else (the item's own tag takes its place, and is a sidebar group of its own):
			//         finish = finish(entry.uFormID, parsed.tag, tagsToClass, entry, parsed);
			//         if (finish) parsed.tag = finish;
			//     }
			Block finish;
			finish.op(Op::kGetLocal3);
			finish.opU(Op::kGetProperty, finishName);
			finish.op(Op::kDup);
			finish.opU(Op::kSetLocal, 6);
			finish.op(Op::kConvertB);
			const auto noFinish = finish.opJ(Op::kIfFalse, To::kHere);
			if (iconRows) {
				finish.opU(Op::kGetLocal, 4);  // entry
			}
			finish.opU(Op::kGetLocal, 6);            // ..., finish
			finish.op(Op::kGetGlobalScope);          // ..., finish, global
			finish.opU(Op::kGetLocal, 4);
			finish.opU(Op::kGetProperty, *mnId);     // ..., finish, global, uFormID
			finish.opU(Op::kGetLocal, 5);
			finish.opU(Op::kGetProperty, mnGetTag);  // ..., uFormID, tag
			finish.op(Op::kGetLocal3);               // ..., tag, tagsToClass
			finish.opU(Op::kGetLocal, 4);            // ..., tagsToClass, entry
			finish.opU(Op::kGetLocal, 5);            // ..., entry, parsed
			finish.opU(Op::kCall, 5);                // ..., answer
			std::size_t noAnswer = 0;
			if (iconRows) {
				finish.opU(Op::kSetProperty, nameOf(dynamic, kIconTagKey));
			} else {
				finish.opU(Op::kSetLocal, 6);
				finish.opU(Op::kGetLocal, 6);
				finish.op(Op::kConvertB);
				noAnswer = finish.opJ(Op::kIfFalse, To::kHere);
				finish.opU(Op::kGetLocal, 5);
				finish.opU(Op::kGetLocal, 6);
				finish.opU(Op::kSetProperty, *mnSetTag);
			}
			finish.land(noFinish);
			if (!iconRows) {
				finish.land(noAnswer);
			}
			finish.opU(Op::kKill, 6);

			std::vector<Edit> edits;
			const auto        askSize = ask.code.size(), finishSize = finish.code.size();
			edits.push_back({ P, 0, std::move(ask) });
			edits.push_back({ T, 0, std::move(finish) });
			std::vector<std::uint8_t> parser;
			try {
				parser = Rebuild(a_bytes, body, Splice(code, list, edits), std::max<std::uint32_t>(body.maxStack, 8) + 1, body.localCount);
			} catch (const Bad& e) {
				return fail(Outcome::kFailed, e.what());
			}

			// The ABC, rebuilt around the new pool entries and bodies.
			const auto putString = [](std::vector<std::uint8_t>& a_out, const char* a_text) {
				PutU30(a_out, static_cast<std::uint32_t>(std::strlen(a_text)));
				Append(a_out, std::span(reinterpret_cast<const std::uint8_t*>(a_text), std::strlen(a_text)));
			};
			const auto                bytes = a_bytes;
			std::vector<std::uint8_t> out;
			out.reserve(bytes.size() + 1024);
			Append(out, bytes.subspan(0, abc.stringCountAt));
			PutU30(out, static_cast<std::uint32_t>(abc.strings.size() + std::size(newStrings)));
			Append(out, bytes.subspan(abc.stringEntriesAt, abc.stringsEnd - abc.stringEntriesAt));
			for (const auto* text : newStrings) {
				putString(out, text);
			}
			Append(out, bytes.subspan(abc.stringsEnd, abc.multinameCountAt - abc.stringsEnd));
			PutU30(out, static_cast<std::uint32_t>(abc.multinames.size() + newNames.size()));
			Append(out, bytes.subspan(abc.multinameEntriesAt, abc.multinamesEnd - abc.multinameEntriesAt));
			for (const auto& m : newNames) {
				out.push_back(m.kind);
				if (m.kind == 0x07) {  // QName: namespace, name
					PutU30(out, m.ns);
					PutU30(out, m.name);
				} else {  // Multiname: name, namespace set
					PutU30(out, m.name);
					PutU30(out, m.nsset);
				}
			}
			std::size_t cursor = abc.multinamesEnd;
			for (std::size_t b = 0; b < abc.bodies.size(); ++b) {
				const auto& each = abc.bodies[b];
				const auto  row = std::ranges::find(rows, b, &Row::body);
				if (each.method != *method && row == rows.end()) {
					continue;
				}
				Append(out, bytes.subspan(cursor, each.start - cursor));
				Append(out, each.method == *method ? parser : row->bytes);
				cursor = each.end;
			}
			Append(out, bytes.subspan(cursor));
			return Patched{ std::move(out),
				"parseItemEntries: " + std::to_string(askSize) + " bytes inserted at offset " + std::to_string(P) + ", " +
					std::to_string(finishSize) + " at " + std::to_string(T) +
					(iconRows ? "; rows draw the items' own icons: " + rowNames :
								"; no rows found, so items with icons of their own are sidebar groups of their own") +
					(itemCount ? "; the single item asks for its icon: " + itemNames : ""),
				rowCount, itemCount };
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
				result.iconRows = patched->rows > 0;
				result.itemIcons = patched->items > 0;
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
