#include "pch.h"

/**/

import Engine.Common;

using namespace hg;

namespace Common {
	namespace {
		[[nodiscard]] std::filesystem::path uniqueTempDir(const std::string_view name_);
	}

	TEST(Result, ExpectedConstructsValue) {
		Result<int, std::string> res = Expected<int> { 5 };

		ASSERT_TRUE(res.has_value());
		EXPECT_EQ(res.value(), 5);
	}

	TEST(Result, UnexpectedConstructsError) {
		Result<int, std::string> res = Unexpected<std::string> { "failed" };

		ASSERT_FALSE(res.has_value());
		EXPECT_EQ(res.error(), "failed");
	}

	TEST(Result, VoidExpected) {
		Result<void, int> res = Expected<void> {};
		EXPECT_TRUE(res.has_value());
	}

	TEST(Result, StaticFactories) {
		const auto ok = Result<int, int>::expected(3);
		const auto err = Result<int, int>::unexpected(9);

		EXPECT_TRUE(ok.has_value());
		EXPECT_EQ(ok.value(), 3);
		EXPECT_FALSE(err.has_value());
		EXPECT_EQ(err.error(), 9);
	}

	TEST(Result, ValueOrFallsBackOnError) {
		const Result<int, int> err = Unexpected<int> { 1 };
		EXPECT_EQ(err.value_or(42), 42);
	}

	TEST(WriteAtomic, WritesAndReplacesTarget) {
		const auto dir = uniqueTempDir("hg_write_atomic_ok");
		std::filesystem::create_directories(dir);
		const auto target = dir / "file.bin";
		const auto first = std::array<u8, 3> { 1, 2, 3 };
		const auto second = std::array<u8, 2> { 9, 8 };

		ASSERT_TRUE(writeAtomic(target, first));
		ASSERT_TRUE(writeAtomic(target, second));
		EXPECT_EQ(std::filesystem::file_size(target), 2uz);

		std::filesystem::remove_all(dir);
	}

	TEST(WriteAtomic, OpenFailureReturnsFalse) {
		const auto target = uniqueTempDir("hg_write_atomic_missing_dir") / "sub" / "file.bin";
		const auto bytes = std::array<u8, 1> { 1 };
		EXPECT_FALSE(writeAtomic(target, bytes));
	}

	TEST(WriteAtomic, RenameFailureLeavesTargetIntact) {
		const auto dir = uniqueTempDir("hg_write_atomic_rename");
		std::filesystem::remove_all(dir);
		std::filesystem::create_directories(dir / "target");
		std::ofstream { dir / "target" / "keep.txt" } << "keep";
		const auto bytes = std::array<u8, 1> { 1 };

		EXPECT_FALSE(writeAtomic(dir / "target", bytes));
		EXPECT_TRUE(std::filesystem::exists(dir / "target" / "keep.txt"));

		std::filesystem::remove_all(dir);
	}

	/**/

	namespace {
		// Per-run name: parallel or aborted runs never share a directory.
		std::filesystem::path uniqueTempDir(const std::string_view name_) {
			return std::filesystem::temp_directory_path() / std::format("{}-{}", name_, std::chrono::steady_clock::now().time_since_epoch().count());
		}
	}
}
