#pragma once

import std;
import Engine.Common;

namespace hg::test {
/* The whole file; empty if it cannot be opened. */
inline String readBytes(ref<const std::filesystem::path> path_) {
	std::ifstream in { path_, std::ios::binary };
	return String { std::istreambuf_iterator<char> { in }, std::istreambuf_iterator<char> {} };
}

/* Removes the file on scope exit, also when an assertion returns early. */
struct TempFile {
	std::filesystem::path path;

	explicit TempFile(const std::string_view name_) :
		path(std::filesystem::temp_directory_path() / std::format("hg_obs_{}.hgtrace", name_)) {
		std::filesystem::remove(path);
	}

	~TempFile() {
		std::error_code ec {};
		std::filesystem::remove(path, ec);
	}

	String bytes() const {
		return readBytes(path);
	}
};
}
