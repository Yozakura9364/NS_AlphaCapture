#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "capture_profiles.hpp"
#include <cstdio>
#include <limits>

#define CHECK(value) do { if (!(value)) { \
	std::fprintf(stderr, "profile check failed on line %d: %s\n", __LINE__, #value); return 1; } } while (false)

int main() {
	using namespace ns_capture;
	settings mode;
	CHECK(read_settings(nullptr, nullptr, nullptr, mode) && !mode.furniture && mode.valid());
	const std::string furniture = "Furniture", character = "Character", typo = "furn";
	const std::string near_value = "0.1", far_value = "0.24", nan = "nan", bad = "0.4xyz";
	CHECK(read_settings(&furniture, &near_value, &far_value, mode) && mode.furniture);
	CHECK(!read_settings(&character, &far_value, &near_value, mode) && mode.furniture);
	CHECK(!read_settings(&typo, nullptr, nullptr, mode));
	CHECK(!read_settings(&character, &nan, nullptr, mode));
	CHECK(!read_settings(&furniture, nullptr, &bad, mode));
	CHECK(!read_settings(&furniture, &near_value, &near_value, mode));
	const std::string roundtrip = depth_text(0.00000125f);
	CHECK(read_settings(&furniture, &roundtrip, nullptr, mode) && mode.near_depth == 0.00000125f);
	CHECK(read_settings(&furniture, &near_value, &far_value, mode));

	// Two rows with D3D row padding, a hole and both cutoff boundaries.
	float depth[2][4] = {{0.1f, 0.24f, 0.05f, -1}, {0, 0.2f, 1, -1}};
	std::vector<uint8_t> rgba(24, 123);
	size_t kept = 0;
	CHECK(mask_frame(mode, depth, sizeof(depth[0]), 3, 2, rgba, kept));
	CHECK(kept == 2 && rgba[0] == 123 && rgba[3] == 255 && rgba[19] == 255);
	CHECK(rgba[4] == 0 && rgba[7] == 0 && rgba[11] == 0 && rgba[15] == 0 && rgba[23] == 0);
	auto white = rgba;
	flatten(white, 255);
	flatten(rgba, 0);
	CHECK(white[0] == 123 && white[4] == 255 && white[7] == 255);
	CHECK(rgba[0] == 123 && rgba[4] == 0 && rgba[7] == 255);
	CHECK(!mask_frame(mode, depth, 4, 3, 2, rgba, kept));
	CHECK(!mask_frame(mode, depth, 16, 3, 1, rgba, kept));
	std::vector<uint8_t> pair(8);
	for (const float d : {0.15f, 0.0f, 1.0f, -1.0f, std::numeric_limits<float>::quiet_NaN()}) {
		const float empty[] = {d, d};
		CHECK(!mask_frame(mode, empty, 8, 2, 1, pair, kept));
	}
	const float unbound[] = {0.15f, -1.0f};
	CHECK(!mask_frame(mode, unbound, 8, 2, 1, pair, kept));

	for (auto invalid : {L"", L"..", L"../test", L"\\test", L"file:stream", L"x.", L"##id", L"tab\t"})
		CHECK(!valid_name(invalid));
	CHECK(valid_name(L"家具 01") && !valid_name(std::wstring(49, L'a')));
	const auto dir = std::wstring(L"test-profiles-") + std::to_wstring(GetCurrentProcessId());
	CHECK(CreateDirectoryW(dir.c_str(), nullptr));
	const auto a = profile_path(dir, L"家具");
	const auto b = profile_path(dir, L"VFX");
	CHECK(write(a, "one", false) && write(b, "two", false));
	CHECK(!write(a, "duplicate", false));
	CHECK(!write(a, std::string(max_ini + 1, 'a')));
	CHECK(write(b, "changed"));
	const auto names = list(dir);
	CHECK(names.size() == 2 && std::find(names.begin(), names.end(), L"家具") != names.end());
	const auto matches = [](const std::wstring &path, const std::string &expected) {
		FILE *file = nullptr;
		if (_wfopen_s(&file, path.c_str(), L"rb") != 0 || !file)
			return false;
		char buffer[64]{};
		const size_t n = fread(buffer, 1, sizeof(buffer), file);
		fclose(file);
		return std::string(buffer, n) == expected;
	};
	CHECK(matches(a, "one") && matches(b, "changed"));
	CHECK(DeleteFileW(a.c_str()) && DeleteFileW(b.c_str()) && RemoveDirectoryW(dir.c_str()));
	std::puts("PROFILE / DEPTH TESTS OK");
	return 0;
}
