#include "pch.h"

/**/

#include "IntegrationFixture.hpp"

/**/

import Engine.Storage.Registry;
import Engine.Storage.System;
import std;

/**/

using namespace hg::engine::storage;
using namespace hg;

namespace StorageModule {
	using ShaderReadTest = MutationIntegrationFixture;

	TEST_F(ShaderReadTest, ResolvesThroughStorage) {
		const auto& root = _scratch.path;
		std::filesystem::create_directories(root / "shader");
		std::ofstream { root / "shader" / "probe.asl", std::ios::binary } << "probe";

		auto lfsOwned = make_uptr<system::LocalFileSystemProvider>();
		auto* const lfs = lfsOwned.get();
		_registry.addProvider(::hg::move(lfsOwned));
		_registry.addRepository(lfs->makeEditorRepository(fs::Path { root }));

		const auto probe = fs::Path { root / "shader" / "probe.asl" };
		EXPECT_EQ(readTextViaStorage(_system, FileEditorScheme, probe).value().value_or(""), "probe");
		// Note: A second read of the same url returns the same text.
		EXPECT_EQ(readTextViaStorage(_system, FileEditorScheme, probe).value().value_or(""), "probe");
		{
			const auto r = readTextViaStorage(_system, FileEditorScheme, fs::Path { root / "shader" / "missing.asl" });
			ASSERT_TRUE(r.has_value());
			EXPECT_FALSE(r.value().has_value());
		}
	}

	class ShaderReadBadPathTest :
		public MutationIntegrationFixture {
	public:
		std::filesystem::path _root {};

		void SetUp() override {
			MutationIntegrationFixture::SetUp();

			_root = _scratch.path;

			auto lfsOwned = make_uptr<system::LocalFileSystemProvider>();
			auto* const lfs = lfsOwned.get();
			_registry.addProvider(::hg::move(lfsOwned));
			_registry.addRepository(lfs->makeEditorRepository(fs::Path { _root }));
		}

		void put(const std::filesystem::path& file_, std::string_view text_) const {
			std::ofstream { file_, std::ios::binary | std::ios::trunc } << text_;
		}
	};

	TEST_F(ShaderReadBadPathTest, MissingFileYieldsNone) {
		{
			const auto r = readTextViaStorage(_system, FileEditorScheme, fs::Path { _root / "missing.asl" });
			ASSERT_TRUE(r.has_value());
			EXPECT_FALSE(r.value().has_value());
		}
	}

	TEST_F(ShaderReadBadPathTest, SchemeWithoutRepositoryYieldsNone) {
		const auto file = _root / "probe.asl";
		put(file, "probe");
		{
			const auto r = readTextViaStorage(_system, UrlScheme { "file+nowhere"sv }, fs::Path { file });
			ASSERT_TRUE(r.has_value());
			EXPECT_FALSE(r.value().has_value());
		}
		// Note: The same file is still readable through the registered scheme.
		EXPECT_EQ(readTextViaStorage(_system, FileEditorScheme, fs::Path { file }).value().value_or(""), "probe");
	}

	TEST_F(ShaderReadBadPathTest, RelativePathYieldsNone) {
		const auto previous = std::filesystem::current_path();
		std::filesystem::current_path(_root);
		put(_root / "rel.asl", "rel");
		const auto result = readTextViaStorage(_system, FileEditorScheme, fs::Path { std::filesystem::path { "rel.asl" } });
		std::filesystem::current_path(previous);
		ASSERT_TRUE(result.has_value());
		EXPECT_FALSE(result.value().has_value());
	}

	TEST_F(ShaderReadBadPathTest, EmptyFileYieldsEmptyText) {
		const auto file = _root / "empty.asl";
		put(file, "");
		// Note: Contract: an existing empty file is `Some("")`, not `None`.
		const auto result = readTextViaStorage(_system, FileEditorScheme, fs::Path { file });
		ASSERT_TRUE(result.has_value() && result.value().has_value());
		EXPECT_TRUE(result.value()->empty());
	}

	TEST_F(ShaderReadBadPathTest, DirectoryPathYieldsNone) {
		std::filesystem::create_directories(_root / "dir");
		{
			const auto r = readTextViaStorage(_system, FileEditorScheme, fs::Path { _root / "dir" });
			ASSERT_TRUE(r.has_value());
			EXPECT_FALSE(r.value().has_value());
		}
	}

	TEST_F(ShaderReadBadPathTest, ReadOnlyFileYieldsContent) {
		const auto file = _root / "ro.asl";
		put(file, "readonly");
		std::filesystem::permissions(file, std::filesystem::perms::owner_read, std::filesystem::perm_options::replace);
		const auto result = readTextViaStorage(_system, FileEditorScheme, fs::Path { file });
		std::filesystem::permissions(file, std::filesystem::perms::owner_all, std::filesystem::perm_options::replace);
		EXPECT_EQ(result.value().value_or(""), "readonly");
	}

	TEST_F(ShaderReadBadPathTest, RewrittenFileIsReadFresh) {
		const auto file = _root / "live.asl";
		put(file, "first");
		ASSERT_EQ(readTextViaStorage(_system, FileEditorScheme, fs::Path { file }).value().value_or(""), "first");

		put(file, "second version");
		const auto second = readTextViaStorage(_system, FileEditorScheme, fs::Path { file });
		EXPECT_EQ(second.value().value_or("<none>"), "second version");
	}
}
