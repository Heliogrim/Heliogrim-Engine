#include "pch.h"

/**/

#include <filesystem>
#include <fstream>
#include <iterator>

#include "ListDir.hpp"

import Engine.Common;
import Tool.Lint;

using namespace hg::tool::lint;
using namespace hg;

namespace hg::test {
	TEST(LintFileWrite, AReplacedFileKeepsItsContentOnAFailure) {
		const auto dir = ListDir {};
		const auto target = dir.path / "b.cpp";
		const auto read = [&target] {
			auto file = std::ifstream { target, std::ios::binary };
			return String { std::istreambuf_iterator<char> { file }, {} };
		};

		EXPECT_TRUE(replaceFile(target, "new\n").has_value());
		EXPECT_EQ(read(), "new\n");

		std::filesystem::permissions(target, std::filesystem::perms::owner_read);
		const auto refused = replaceFile(target, "other\n");
		std::filesystem::permissions(target, std::filesystem::perms::owner_all);

		ASSERT_FALSE(refused.has_value());
		EXPECT_NE(refused.error().message().find("read-only"), String::npos);
		EXPECT_EQ(read(), "new\n");
		EXPECT_FALSE(replaceFile(dir.path / "gone" / "a.cpp", "x").has_value());
		// b.cpp, sub and notes.txt, no temporary file is left
		EXPECT_EQ(std::distance(std::filesystem::directory_iterator { dir.path }, {}), 3);
	}
}
