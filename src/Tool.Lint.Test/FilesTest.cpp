#include "pch.h"

/**/

#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <system_error>

#include "ListDir.hpp"

import Engine.Common;
import Tool.Lint;

using namespace hg::tool::lint;
using namespace hg;

namespace hg::test {
	TEST(LintFiles, DirectoriesAreWalkedAndEveryFileIsListedOnce) {
		const auto dir = ListDir {};
		const Array<std::filesystem::path, 2uz> named { dir.path, dir.path / "b.cpp" };

		const auto list = listFiles(named, {});

		EXPECT_TRUE(list.failures.empty());
		ASSERT_EQ(list.files.size(), 2uz);
		EXPECT_TRUE(list.files[0].shown.ends_with("/b.cpp"));
		EXPECT_TRUE(list.files[1].shown.ends_with("/sub/a.ccm"));
	}

	TEST(LintFiles, LinksToDirectoriesAreNotFollowed) {
		const auto dir = ListDir {};
		const auto junction = dir.path / "sub" / "junction";
		const auto link = dir.path / "sub" / "link";
		auto ec = std::error_code {};
		std::filesystem::create_directory_symlink(dir.path, link, ec);
		#ifndef _WIN32
		ASSERT_FALSE(ec) << ec.message();
		#else
		// a junction needs no privilege, unlike a symbolic link
		ASSERT_EQ(
			std::system(std::format("mklink /J \"{}\" \"{}\" >nul", junction.string(), dir.path.string()).c_str()),
			0
		);
		#endif

		const Array<std::filesystem::path, 1uz> named { dir.path };
		const auto list = listFiles(named, {});

		// removed first: the clean up must not go through them
		std::filesystem::remove(junction, ec);
		std::filesystem::remove(link, ec);

		EXPECT_TRUE(list.failures.empty());
		EXPECT_EQ(list.files.size(), 2uz);
	}

	TEST(LintFiles, AnUnreadableDirectoryIsNamedAndTheWalkGoesOn) {
		const auto dir = ListDir {};

		// only the own temporary directory, restored by the destructor
		struct Denied {
		public:
			~Denied() {
				set(false);
			}

		public:
			std::filesystem::path path;

		public:
			void set(const bool denied_) const {
				#ifdef _WIN32
				std::system(
					std::format(
						"icacls \"{}\" {} >nul",
						path.string(),
						denied_ ? "/deny *S-1-1-0:(RD)" : "/remove:d *S-1-1-0"
					).c_str()
				);
				#else
				std::filesystem::permissions(
					path,
					denied_ ? std::filesystem::perms::none : std::filesystem::perms::owner_all
				);
				#endif
			}
		};

		// sorts and is listed before `sub`, so that the walk has to go on
		std::filesystem::create_directories(dir.path / "a_denied");
		const auto denied = Denied { dir.path / "a_denied" };
		denied.set(true);

		const Array<std::filesystem::path, 1uz> named { dir.path };
		const auto list = listFiles(named, {});

		ASSERT_EQ(list.failures.size(), 1uz);
		EXPECT_NE(list.failures[0].message().find("a_denied"), String::npos);
		EXPECT_EQ(list.files.size(), 2uz);
	}

	TEST(LintFiles, OnlyANamedPathMayNotBeMissing) {
		const auto dir = ListDir {};
		const Array<std::filesystem::path, 1uz> gone { dir.path / "gone.cpp" };

		EXPECT_EQ(listFiles(gone, {}).failures.size(), 1uz);
		EXPECT_TRUE(listFiles({}, gone).failures.empty());
	}

	TEST(LintFiles, OnlyANamedFileMayNotHaveAnotherExtension) {
		const auto dir = ListDir {};
		std::ofstream { dir.path / "C.CPP" } << "x\n";
		const Array<std::filesystem::path, 1uz> other { dir.path / "notes.txt" };
		const Array<std::filesystem::path, 1uz> upper { dir.path / "C.CPP" };

		const auto refused = listFiles(other, {});
		ASSERT_EQ(refused.failures.size(), 1uz);
		EXPECT_EQ(refused.failures.front().code(), &codes::lint("not-a-source"));
		EXPECT_TRUE(listFiles({}, other).failures.empty());
		EXPECT_EQ(listFiles(upper, {}).files.size(), 1uz);
	}
}
