#pragma once

#include <windows.h>
#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <string>
#include <vector>

namespace ns_capture {

struct settings {
	bool furniture = false;
	float near_depth = 0.0f;
	float far_depth = 0.135f;

	bool valid() const {
		return near_depth >= 0.0f && near_depth < far_depth && far_depth <= 1.0f;
	}
	bool contains(float depth) const {
		return depth > 0.0f && depth < 1.0f && depth >= near_depth && depth < far_depth;
	}
};

inline bool read_settings(const std::string *mode, const std::string *near_text,
	const std::string *far_text, settings &result) {
	settings fresh;
	if (mode && *mode != "Character" && *mode != "Furniture")
		return false;
	fresh.furniture = mode && *mode == "Furniture";
	const auto parse = [](const std::string *input, float &value) {
		if (!input)
			return true;
		const auto end = input->data() + input->size();
		const auto parsed = std::from_chars(input->data(), end, value);
		return parsed.ec == std::errc{} && parsed.ptr == end && std::isfinite(value);
	};
	if (!parse(near_text, fresh.near_depth) || !parse(far_text, fresh.far_depth) || !fresh.valid())
		return false;
	result = fresh;
	return true;
}

inline std::string depth_text(float value) {
	char buffer[48];
	const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
	return std::string(buffer, result.ptr);
}

// Apply a straight-alpha mask to a copy of the screenshot. Never publish a
// flat/empty mask as a successful frame. Mapped D3D rows may have padding.
inline bool mask_frame(const settings &range, const void *data, size_t pitch,
	size_t width, size_t height, std::vector<uint8_t> &rgba, size_t &kept) {
	kept = 0;
	if (!data || !range.valid() || !width || !height || width > pitch / sizeof(float) ||
		rgba.size() / 4 / width != height || rgba.size() != width * height * 4)
		return false;
	for (size_t y = 0; y < height; ++y) {
		const auto row = static_cast<const uint8_t *>(data) + y * pitch;
		for (size_t x = 0; x < width; ++x) {
			float d;
			std::memcpy(&d, row + x * sizeof(float), sizeof(float));
			if (!std::isfinite(d) || d < 0)
				return false;
			auto pixel = rgba.data() + (y * width + x) * 4;
			if (range.contains(d)) {
				pixel[3] = 255;
				++kept;
			} else {
				pixel[0] = pixel[1] = pixel[2] = pixel[3] = 0;
			}
		}
	}
	return kept > 0 && kept < width * height;
}

inline void flatten(std::vector<uint8_t> &rgba, uint8_t background) {
	for (size_t i = 0; i + 3 < rgba.size(); i += 4) {
		if (rgba[i + 3] == 0)
			rgba[i] = rgba[i + 1] = rgba[i + 2] = background;
		rgba[i + 3] = 255;
	}
}

inline bool valid_name(const std::wstring &name) {
	return !name.empty() && name.size() <= 48 && name.front() != L' ' &&
		name.back() != L' ' && name.back() != L'.' &&
		name.find_first_of(L"\\/:*?\"<>|#") == std::wstring::npos &&
		std::none_of(name.begin(), name.end(), [](wchar_t c) { return c < 32; });
}

// Only files in our own namespace are selectable. A prefix keeps reserved
// device names (CON, AUX, ...) from ever becoming a filename.
inline std::wstring profile_path(const std::wstring &dir, const std::wstring &name) {
	return valid_name(name) ? dir + L"\\p-" + name + L".ini" : L"";
}

inline std::vector<std::wstring> list(const std::wstring &dir) {
	std::vector<std::wstring> names;
	WIN32_FIND_DATAW file{};
	HANDLE handle = FindFirstFileW((dir + L"\\p-*.ini").c_str(), &file);
	if (handle == INVALID_HANDLE_VALUE)
		return names;
	do {
		if (file.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT))
			continue;
		const std::wstring filename(file.cFileName);
		if (filename.size() <= 6)
			continue;
		const auto name = filename.substr(2, filename.size() - 6);
		if (valid_name(name) && filename == L"p-" + name + L".ini")
			names.push_back(name);
	} while (FindNextFileW(handle, &file));
	FindClose(handle);
	std::sort(names.begin(), names.end());
	return names;
}

constexpr size_t max_ini = 1024 * 1024;

// Same-directory temp file. A failed copy, full disk or duplicate name never
// truncates the original profile or overwrites another user's existing copy.
inline bool write(const std::wstring &path, const std::string &bytes, bool replace = true) {
	if (path.empty() || bytes.size() > max_ini)
		return false;
	const auto temp = path + L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
	HANDLE out = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL, nullptr);
	if (out == INVALID_HANDLE_VALUE)
		return false;
	DWORD written = 0;
	const bool ok = WriteFile(out, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr)
		&& written == bytes.size() && FlushFileBuffers(out);
	CloseHandle(out);
	if (ok && MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH |
		(replace ? MOVEFILE_REPLACE_EXISTING : 0)))
		return true;
	DeleteFileW(temp.c_str());
	return false;
}

} // namespace ns_capture
