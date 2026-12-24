#pragma once

#include <filesystem>
#include <format>
#include <fstream>
#include <random>
#include <system_error>

namespace hg::test {
	struct ListDir {
	public:
		[[nodiscard]] ListDir() :
			path(
				std::filesystem::temp_directory_path() /
				std::format("hg_tool_lint_list_{:08x}", std::random_device {}())
			) {
			std::filesystem::create_directories(path / "sub");
			for (const auto name : { "b.cpp", "sub/a.ccm", "notes.txt" }) {
				std::ofstream { path / name } << "x\n";
			}
		}

		~ListDir() {
			auto ec = std::error_code {};
			std::filesystem::remove_all(path, ec);
		}

	public:
		std::filesystem::path path;
	};
}
