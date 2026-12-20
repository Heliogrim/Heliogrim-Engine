#include "pch.h"

/**/

#ifdef _WIN32
#include <process.h>
#endif

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Accel.Pipeline;
import Engine.Accel.Storage;
import Engine.Common;
import Engine.Logging;
import std;

using namespace hg::engine::accel::lang::ir;
using namespace hg::engine::accel;
using namespace hg;

namespace {
	[[nodiscard]] PipelineKey keyOf(const u64 mod_) {
		auto key = PipelineKey {};
		key.stages.push_back({ mod_, 2uLL, 3uLL });
		key.follows = 1uLL;
		return key;
	}

	[[nodiscard]] InterfaceEntry bindEntry(String id_, const BindClass cls_, const bool input_) {
		auto entry = InterfaceEntry {};
		entry.id = std::move(id_);
		entry.mode = BindMode::eBind;
		entry.cls = cls_;
		entry.input = input_;
		entry.typeName = "buffer";
		return entry;
	}

	/* vertex + fragment; `seed_` is the second word of the first stage */
	[[nodiscard]] PipelineArtifact artifactOf(const u32 seed_) {
		auto artifact = PipelineArtifact {};
		/* header, then one OpEntryPoint (4 words) with execution model 0 (vertex) / 4 (fragment) */
		artifact.stages.push_back({ spirvMagic, seed_, 3uL, 0uL, 0uL, (4uL << 16uL) | 15uL, 0uL, 1uL, 0uL });
		artifact.stages.push_back({ spirvMagic, seed_, 3uL, 0uL, 0uL, (4uL << 16uL) | 15uL, 4uL, 1uL, 0uL });
		artifact.flags = { StageFlagBits::eVertex, StageFlagBits::eFragment };
		artifact.layout.push_back({ "albedo", 0uL, 0uL, BindType::eTexture });
		artifact.layout.push_back({ "scratch", 0uL, 1uL, BindType::eStorageBuffer });
		artifact.constants.push_back({ StageFlags { StageFlagBits::eVertex }, 0uL, 16uL });

		auto vertex = InterfaceDesc {};
		vertex.stage = EntryKind::eVertex;
		auto position = InterfaceEntry {};
		position.id = "position";
		position.type.index = 2uL;
		position.typeName = "vec4";
		vertex.entries.push_back(std::move(position));
		artifact.interfaces.push_back(std::move(vertex));

		auto fragment = InterfaceDesc {};
		fragment.stage = EntryKind::eFragment;
		fragment.entries.push_back(bindEntry("albedo", BindClass::eTexture, true));
		/* written storage buffers are outputs */
		fragment.entries.push_back(bindEntry("scratch", BindClass::eStorageBuffer, false));
		auto color = InterfaceEntry {};
		color.id = "color";
		color.type.index = 4uL;
		color.input = false;
		color.typeName = "vec4";
		fragment.entries.push_back(std::move(color));
		fragment.specConstantIds = { "quality" };
		artifact.interfaces.push_back(std::move(fragment));

		artifact.vertexInput.stride = 16uL;
		artifact.vertexInput.rate = VertexRate::eInstance;
		artifact.vertexInput.attributes.push_back({ "position", 0uL, 4uL, 109uL });
		artifact.specConstants.push_back({ "quality", 0uL });
		return artifact;
	}

	[[nodiscard]] Vector<u8> blobOf() {
		auto blob = Vector<u8> {};
		for (u8 i = 0; i < 64u; ++i) {
			blob.push_back(i);
		}

		return blob;
	}

	constexpr auto driverFile = "accel-driver-1-2.bin";
}

namespace AccelCompile {
	class PipelineCacheFiles :
		public ::testing::Test {
	public:
		std::filesystem::path dir;

	public:
		void SetUp() override {
			// the failure paths log; a fresh logger per test keeps filtered runs independent
			Logger::destroy();
			Logger::setup();
			// every discovered test runs in its own process, so the name needs the process id
#ifdef _WIN32
			const auto process = static_cast<u32>(::_getpid());
#else
			const auto process = std::random_device {}();
#endif
			dir = std::filesystem::temp_directory_path() /
				std::format("hg-pcf-{}-{}", process, ::testing::UnitTest::GetInstance()->current_test_info()->name());
			std::filesystem::remove_all(dir);
		}

	public:
		void TearDown() override {
			Logger::destroy();
			Logger::setup();
			auto ec = std::error_code {};
			std::filesystem::remove_all(dir, ec);
		}
	};

	TEST_F(PipelineCacheFiles, MissingDirLoadsEmpty) {
		::hg::engine::accel::PipelineCacheFiles files { dir / "nope" };
		auto store = ArtifactStore {};
		auto blob = Vector<u8> {};
		files.load(store, blob, driverFile);
		EXPECT_EQ(store.size(), 0uz);
		EXPECT_TRUE(blob.empty());
	}

	TEST_F(PipelineCacheFiles, SaveThenLoadRoundTrips) {
		{
			::hg::engine::accel::PipelineCacheFiles files { dir };
			auto store = ArtifactStore {};
			store.insert(keyOf(1uLL), artifactOf(1uL));
			store.insert(keyOf(5uLL), artifactOf(2uL));
			const auto blob = blobOf();
			files.save(store, blob, driverFile);
		}

		::hg::engine::accel::PipelineCacheFiles files { dir };
		auto loaded = ArtifactStore {};
		auto blob = Vector<u8> {};
		files.load(loaded, blob, driverFile);
		EXPECT_EQ(loaded.size(), 2uz);
		EXPECT_NE(loaded.find(keyOf(1uLL)), nullptr);
		EXPECT_NE(loaded.find(keyOf(5uLL)), nullptr);
		EXPECT_EQ(blob, blobOf());
	}

	TEST_F(PipelineCacheFiles, EmptyDriverFileNameRoundTripsArtifactsWithoutBlob) {
		{
			::hg::engine::accel::PipelineCacheFiles files { dir };
			auto store = ArtifactStore {};
			store.insert(keyOf(1uLL), artifactOf(1uL));
			const auto blob = blobOf();
			files.save(store, blob, "");
		}

		::hg::engine::accel::PipelineCacheFiles files { dir };
		auto loaded = ArtifactStore {};
		auto blob = Vector<u8> {};
		files.load(loaded, blob, "");
		EXPECT_EQ(loaded.size(), 1uz);
		EXPECT_NE(loaded.find(keyOf(1uLL)), nullptr);
		EXPECT_TRUE(blob.empty());
	}

	TEST_F(PipelineCacheFiles, CleanStoreIsNotRewritten) {
		::hg::engine::accel::PipelineCacheFiles files { dir };
		auto store = ArtifactStore {};
		store.insert(keyOf(1uLL), artifactOf(1uL));
		const auto blob = blobOf();
		files.save(store, blob, driverFile);

		const auto artifactsAt = dir / "accel-artifacts.bin";
		const auto driverAt = dir / driverFile;
		const auto artifactsTime = std::filesystem::last_write_time(artifactsAt);
		const auto driverTime = std::filesystem::last_write_time(driverAt);
		std::this_thread::sleep_for(std::chrono::milliseconds(50));

		files.save(store, blob, driverFile);
		EXPECT_EQ(std::filesystem::last_write_time(artifactsAt), artifactsTime);
		EXPECT_EQ(std::filesystem::last_write_time(driverAt), driverTime);
	}

	TEST_F(PipelineCacheFiles, EmptyDirDisablesPersistence) {
		::hg::engine::accel::PipelineCacheFiles files { std::filesystem::path {} };
		auto store = ArtifactStore {};
		store.insert(keyOf(1uLL), artifactOf(1uL));
		const auto blob = blobOf();
		files.save(store, blob, driverFile);
		EXPECT_TRUE(store.dirty());

		auto loaded = ArtifactStore {};
		auto loadedBlob = Vector<u8> {};
		files.load(loaded, loadedBlob, driverFile);
		EXPECT_EQ(loaded.size(), 0uz);
		EXPECT_TRUE(loadedBlob.empty());
	}

	TEST_F(PipelineCacheFiles, FailedWriteKeepsOldFile) {
		::hg::engine::accel::PipelineCacheFiles files { dir };
		auto store = ArtifactStore {};
		store.insert(keyOf(1uLL), artifactOf(1uL));
		files.save(store, {}, driverFile);

		const auto target = dir / "accel-artifacts.bin";
		const auto before = std::filesystem::file_size(target);
		// a directory in place of the per-process temp file makes the write fail
		std::filesystem::create_directory(dir / std::format("accel-artifacts.bin.{}.tmp", ::_getpid()));
		store.insert(keyOf(5uLL), artifactOf(2uL));
		files.save(store, {}, driverFile);
		EXPECT_EQ(std::filesystem::file_size(target), before);
	}

	TEST_F(PipelineCacheFiles, LoadThenSaveWithoutChangeWritesNothing) {
		{
			::hg::engine::accel::PipelineCacheFiles files { dir };
			auto store = ArtifactStore {};
			store.insert(keyOf(1uLL), artifactOf(1uL));
			const auto blob = blobOf();
			files.save(store, blob, driverFile);
		}

		::hg::engine::accel::PipelineCacheFiles files { dir };
		auto loaded = ArtifactStore {};
		auto blob = Vector<u8> {};
		files.load(loaded, blob, driverFile);

		const auto artifactsAt = dir / "accel-artifacts.bin";
		const auto driverAt = dir / driverFile;
		const auto artifactsTime = std::filesystem::last_write_time(artifactsAt);
		const auto driverTime = std::filesystem::last_write_time(driverAt);
		std::this_thread::sleep_for(std::chrono::milliseconds(50));

		files.save(loaded, blob, driverFile);
		EXPECT_EQ(std::filesystem::last_write_time(artifactsAt), artifactsTime);
		EXPECT_EQ(std::filesystem::last_write_time(driverAt), driverTime);
	}

	TEST_F(PipelineCacheFiles, OversizedFileLoadsEmpty) {
		{
			::hg::engine::accel::PipelineCacheFiles files { dir };
			auto store = ArtifactStore {};
			store.insert(keyOf(1uLL), artifactOf(1uL));
			const auto blob = blobOf();
			files.save(store, blob, driverFile);
		}

		::hg::engine::accel::PipelineCacheFiles files { dir, 1uLL, 1uLL };
		auto loaded = ArtifactStore {};
		auto blob = Vector<u8> {};
		files.load(loaded, blob, driverFile);
		EXPECT_EQ(loaded.size(), 0uz);
		EXPECT_TRUE(blob.empty());
	}

	TEST(PipelineCacheDir, EndsInHeliogrimCachePipelines) {
#ifdef _WIN32
		const auto dir = defaultPipelineCacheDir();
		ASSERT_FALSE(dir.empty());
		EXPECT_EQ(dir.filename(), "Pipelines");
		EXPECT_EQ(dir.parent_path().filename(), "Cache");
		EXPECT_EQ(dir.parent_path().parent_path().filename(), "Heliogrim");
		if (const auto* const local = std::getenv("LOCALAPPDATA"); local != nullptr) {
			EXPECT_EQ(dir.parent_path().parent_path().parent_path(), std::filesystem::path { local });
		}
#else
		EXPECT_TRUE(defaultPipelineCacheDir().empty());
#endif
	}
}
