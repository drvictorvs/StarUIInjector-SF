// Runs the plugin's SWF patch on files, for testing outside the game:
//     swfpatch <in.swf> <out.swf>
#include "SwfPatch.h"

#include <cstdio>
#include <fstream>
#include <iterator>

int main(int argc, char** argv)
{
	if (argc != 3) {
		std::fprintf(stderr, "usage: swfpatch <in.swf> <out.swf>\n");
		return 2;
	}
	std::ifstream             in(argv[1], std::ios::binary);
	std::vector<std::uint8_t> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
	const auto                result = SUII::SwfPatch::PatchStarUIParser(data);
	static const char*        names[]{ "patched", "already patched", "not StarUI", "failed" };
	std::printf("%s: %s (%s)\n", argv[1], names[static_cast<int>(result.outcome)], result.message.c_str());
	if (result.outcome == SUII::SwfPatch::Outcome::kPatched) {
		std::ofstream out(argv[2], std::ios::binary);
		out.write(reinterpret_cast<const char*>(result.swf.data()), static_cast<std::streamsize>(result.swf.size()));
	}
	return result.outcome == SUII::SwfPatch::Outcome::kPatched ? 0 : 1;
}
