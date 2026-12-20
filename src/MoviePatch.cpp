#include "MoviePatch.h"

#include "AddressCheck.h"
#include "GameIDs.h"
#include "Settings.h"
#include "SwfPatch.h"

namespace SUII::MoviePatch
{
	namespace
	{
		using OpenFileEx_t = void* (*)(void* a_opener, const char* a_url, void* a_log, std::int32_t a_flags, std::int32_t a_mode);
		OpenFileEx_t g_openFileEx = nullptr;

		std::uintptr_t g_memoryFileVTables[2]{};  // ScaleformFile::MemoryFile, Scaleform::MemoryFile

		// Scaleform::MemoryFile as OpenFileEx builds it (Starfield 1.16.244).
		struct MemoryFile
		{
			std::uintptr_t      vtable;    // 00
			std::int32_t        refCount;  // 08
			std::uint32_t       pad0C;     // 0C
			void*               path;      // 10 Scaleform::String
			const std::uint8_t* data;      // 18
			std::int32_t        size;      // 20
			std::int32_t        position;  // 24
			bool                valid;     // 28
		};
		static_assert(offsetof(MemoryFile, data) == 0x18);
		static_assert(offsetof(MemoryFile, size) == 0x20);
		static_assert(offsetof(MemoryFile, position) == 0x24);
		static_assert(offsetof(MemoryFile, valid) == 0x28);

		// What the plugin did with one version of one movie (keyed by name, size and contents), kept
		// for the session: the game reads the patched movie straight from here.
		struct Movie
		{
			SwfPatch::Outcome         outcome;
			std::vector<std::uint8_t> patched;
		};
		std::mutex                                             g_lock;
		std::unordered_map<std::string, std::unique_ptr<Movie>> g_movies;
		std::unordered_set<std::string>                        g_warned;
		std::unordered_set<std::string>                        g_iconRows;  // file names of movies whose rows draw the items' own icons

		std::string FileName(std::string_view a_url)
		{
			const auto slash = a_url.find_last_of("/\\");
			return Lower(slash == std::string_view::npos ? a_url : a_url.substr(slash + 1));
		}

		std::uint64_t Hash(const std::uint8_t* a_data, std::size_t a_size)
		{
			std::uint64_t h = 1469598103934665603ull;  // FNV-1a
			for (std::size_t i = 0; i < a_size; ++i) {
				h = (h ^ a_data[i]) * 1099511628211ull;
			}
			return h;
		}

		void WarnOnce(const std::string& a_key, std::string_view a_text)
		{
			const std::scoped_lock lock(g_lock);
			if (g_warned.insert(a_key).second) {
				REX::WARN("{}", a_text);
			}
		}

		void Patch(void* a_file, const char* a_url, const std::string& a_name)
		{
			auto* file = static_cast<MemoryFile*>(a_file);
			if (file->vtable != g_memoryFileVTables[0] && file->vtable != g_memoryFileVTables[1]) {
				WarnOnce(a_name + ":type", std::format("{}: the game didn't open it as a memory file; left as it is", a_url));
				return;
			}
			if (!file->valid || !file->data || file->size < 8 || file->position != 0) {
				return;  // the game couldn't read it; nothing to patch
			}
			const auto size = static_cast<std::size_t>(file->size);
			const auto key = std::format("{}:{}:{:016X}", a_name, size, Hash(file->data, size));

			const std::scoped_lock lock(g_lock);
			auto&                  movie = g_movies[key];
			if (!movie) {
				const auto start = std::chrono::steady_clock::now();
				auto       result = SwfPatch::PatchStarUIParser({ file->data, size });
				const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
				movie = std::make_unique<Movie>(Movie{ result.outcome, std::move(result.swf) });
				switch (result.outcome) {
				case SwfPatch::Outcome::kPatched:
					REX::INFO("{}: StarUI's parser now asks the plugin for tags and colors ({}; {} -> {} bytes, {:.1f} ms)", a_url, result.message, size,
						movie->patched.size(), ms);
					if (result.iconRows) {
						g_iconRows.insert(a_name);
					}
					break;
				case SwfPatch::Outcome::kAlreadyPatched:
					REX::INFO("{}: already patched on disk ({}); left as it is", a_url, result.message);
					break;
				case SwfPatch::Outcome::kNotStarUI:
					REX::INFO("{}: not one of StarUI's menus ({}); left as it is", a_url, result.message);
					break;
				case SwfPatch::Outcome::kFailed:
					REX::WARN("{}: StarUI's parser isn't in a shape the patch knows ({}); left as it is, so items show StarUI's icon "
							  "briefly before the plugin's",
						a_url, result.message);
					break;
				}
			}
			if (movie->outcome == SwfPatch::Outcome::kPatched) {
				file->data = movie->patched.data();
				file->size = static_cast<std::int32_t>(movie->patched.size());
				file->position = 0;
			}
		}

		void* OpenFileEx(void* a_opener, const char* a_url, void* a_log, std::int32_t a_flags, std::int32_t a_mode)
		{
			void* file = g_openFileEx(a_opener, a_url, a_log, a_flags, a_mode);
			if (file && a_url) {
				try {
					const auto name = FileName(a_url);
					if (Settings::Get().PatchesMovie(name)) {  // bPatchStarUIParser, sPatchedMovies
						Patch(file, a_url, name);
					}
				} catch (const std::exception& e) {
					REX::ERROR("{}: {}", a_url, e.what());
				}
			}
			return file;
		}

		// The class a vtable belongs to, by its RTTI (complete object locator just before it).
		bool IsVTableOf(std::uintptr_t a_vtable, std::string_view a_class)
		{
			const auto base = REX::FModule::GetExecutingModule().GetBaseAddress();
			const auto inImage = [&](std::uintptr_t a) { return a > base && a < base + 0x20000000; };
			if (!inImage(a_vtable)) {
				return false;
			}
			const auto locator = *reinterpret_cast<const std::uintptr_t*>(a_vtable - sizeof(void*));
			if (!inImage(locator)) {
				return false;
			}
			const auto offset = *reinterpret_cast<const std::uint32_t*>(locator + 0x04);
			const auto typeDescriptor = base + *reinterpret_cast<const std::uint32_t*>(locator + 0x0C);
			if (offset != 0 || !inImage(typeDescriptor)) {
				return false;
			}
			const auto* name = reinterpret_cast<const char*>(typeDescriptor + 0x10);
			return std::string_view(name, strnlen(name, 128)) == a_class;
		}
	}

	bool IconRows(std::string_view a_stem)
	{
		const std::scoped_lock lock(g_lock);
		return std::ranges::any_of(g_iconRows, [&](const std::string& a_name) { return a_name.starts_with(a_stem); });
	}

	bool Install()
	{
		// Installed even with bPatchStarUIParser = 0, which the hook checks for each movie: OSF Settings,
		// read after this, may say otherwise.
		const auto& settings = Settings::Get();
		for (const auto id : { GameID::FileOpenerVTable.id(), GameID::FileOpener_OpenFileEx.id(), GameID::BethesdaMemoryFileVTable.id(),
				 GameID::ScaleformMemoryFileVTable.id() }) {
			if (!Address::IsPresent(id)) {
				REX::ERROR("Address Library ID {} is missing; StarUI's movies are not patched", id);
				return false;
			}
		}
		REL::Relocation<std::uintptr_t> opener{ GameID::FileOpenerVTable };
		const std::uintptr_t            memoryFiles[2]{ REL::Relocation<std::uintptr_t>{ GameID::BethesdaMemoryFileVTable }.address(),
            REL::Relocation<std::uintptr_t>{ GameID::ScaleformMemoryFileVTable }.address() };
		if (!IsVTableOf(opener.address(), ".?AVBSScaleformFileOpener@@") || !IsVTableOf(memoryFiles[0], ".?AVMemoryFile@ScaleformFile@@") ||
			!IsVTableOf(memoryFiles[1], ".?AVMemoryFile@Scaleform@@")) {
			REX::ERROR("The Scaleform file classes aren't where this version expects them; StarUI's movies are not patched");
			return false;
		}
		g_memoryFileVTables[0] = memoryFiles[0];
		g_memoryFileVTables[1] = memoryFiles[1];

		const auto slot = opener.address() + sizeof(void*) * GameID::kOpenFileExSlot;
		if (*reinterpret_cast<const std::uintptr_t*>(slot) != REL::Relocation<std::uintptr_t>{ GameID::FileOpener_OpenFileEx }.address()) {
			REX::WARN("The game's Scaleform OpenFileEx was already replaced (by another plugin?); the plugin calls through it");
		}
		g_openFileEx = reinterpret_cast<OpenFileEx_t>(opener.write_vfunc(GameID::kOpenFileExSlot, &OpenFileEx));

		std::string names;
		for (const auto& name : settings.patchedMovies) {
			names += (names.empty() ? "" : ", ") + name;
		}
		REX::INFO("StarUI's movies are patched in memory as the game loads them{}: {}", settings.patchStarUIParser ? "" : " (not now: bPatchStarUIParser = 0)",
			names.empty() ? "(none listed)" : names);
		return true;
	}
}
