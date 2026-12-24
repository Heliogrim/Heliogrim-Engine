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

	TEST(LintFileWrite, AFileWhichChangedSinceItWasReadIsNotReplaced) {
		const auto dir = ListDir {};
		const auto target = dir.path / "b.cpp";
		ASSERT_TRUE(replaceFile(target, "saved\n").has_value());

		const auto refused = replaceFile(target, "formatted\n", "read\n");
		ASSERT_FALSE(refused.has_value());
		EXPECT_NE(refused.error().message().find("changed while it was being formatted"), String::npos);

		EXPECT_TRUE(replaceFile(target, "formatted\n", "saved\n").has_value());
		// b.cpp, sub and notes.txt
		EXPECT_EQ(std::distance(std::filesystem::directory_iterator { dir.path }, {}), 3);
	}

	TEST(LintFileWrite, AFileWithASecondHardLinkIsNotFormatted) {
		const auto dir = ListDir {};
		const auto target = dir.path / "b.cpp";
		ASSERT_TRUE(replaceFile(target, "read\n").has_value());
		std::filesystem::create_hard_link(target, dir.path / "sub" / "other.cpp");

		const auto refused = replaceFile(target, "formatted\n", "read\n");

		ASSERT_FALSE(refused.has_value());
		EXPECT_NE(refused.error().message().find("more than one hard link"), String::npos);
		EXPECT_EQ(std::filesystem::hard_link_count(target), 2u);
	}
}
