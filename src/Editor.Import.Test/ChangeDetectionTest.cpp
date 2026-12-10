#include "pch.h"

#if _WIN32
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#endif

/**/

import Editor.Import;
import Engine.Common;
import Engine.Crypto;
import Engine.Filesystem;
import std;

using namespace hg::editor::import;
using namespace hg;

namespace ChangeDetectionTests {
	namespace {
		constexpr auto gltfExtensions = std::array<StringView, 1> { ".gltf" };

		class FakeTranslator final :
			public Translator {
		public:
			TranslatorInfo _info { "gltf", 2u, gltfExtensions, true };

			ref<const TranslatorInfo> info() const noexcept override { return _info; }

			SettingsSchema settingsSchema() const override { return {}; }

			Result<ScenePreview, engine::diag::Diagnostic> preview(ref<const SourceSet>) const override {
				return ScenePreview {};
			}

			Result<NeutralScene, engine::diag::Diagnostic> translate(
				ref<const SourceSet>,
				ref<const ImportSettings>,
				ref<engine::diag::DiagnosticSink>
			) const override {
				return NeutralScene {};
			}
		};

		struct Fixture {
			TranslatorRegistry registry;
			ImportRecord record;
			DenseMap<Utf8String, std::pair<u64, s64>> disk;
			DenseMap<Utf8String, Sha256Digest> hashes;
			DenseSet<Utf8String> locked;
			u32 hashCalls = 0u;

			explicit Fixture(const Utf8StringView source_ = u8"a.gltf") {
				registry.add(std::make_unique<FakeTranslator>());
				record.translatorId = "gltf";
				record.translatorVersion = 2u;
				stamp(record.source, source_, 10uLL, 100LL, 1u);
				auto& dep = record.dependencies.emplace_back();
				stamp(dep, u8"a.bin", 20uLL, 200LL, 2u);
			}

			void stamp(ref<FileStamp> s_, const Utf8StringView name_, const u64 size_, const s64 mtime_, const u8 h_) {
				s_.path = fs::Path::fromUtf8(name_).value();
				s_.size = size_;
				s_.mtime = mtime_;
				s_.hash.fill(h_);
				disk.insert_or_assign(Utf8String { name_ }, std::pair<u64, s64> { size_, mtime_ });
				hashes.insert_or_assign(Utf8String { name_ }, s_.hash);
			}

			Staleness run() {
				const auto stat = [this](ref<const fs::Path> p_) -> Opt<std::pair<u64, s64>> {
					const auto it = disk.find(p_.toUtf8().value());
					return it == disk.end() ? Opt<std::pair<u64, s64>> { None } : SomeVal<std::pair<u64, s64>>(it->second);
				};
				const auto hash = [this](ref<const fs::Path> p_) -> Result<Sha256Digest, OpenFailure> {
					++hashCalls;
					if (locked.contains(p_.toUtf8().value())) {
						return Unexpected<OpenFailure> { OpenFailure { true } };
					}
					const auto it = hashes.find(p_.toUtf8().value());
					if (it == hashes.end()) {
						return Unexpected<OpenFailure> { OpenFailure { false } };
					}
					return it->second;
				};
				const auto probe = FileProbe { stat, hash };
				return detect(record, registry, probe);
			}
		};
	}

	TEST(ChangeDetection, SameStampNoHash) {
		auto fx = Fixture {};
		EXPECT_EQ(fx.run(), Staleness::eCurrent);
		EXPECT_EQ(fx.hashCalls, 0u);
	}

	TEST(ChangeDetection, NonAsciiSourceUnchangedIsCurrent) {
		auto fx = Fixture { u8"\u65E5\u672C/a.gltf" };
		ASSERT_TRUE(fx.record.source.path.toUtf8().has_value());
		EXPECT_EQ(fx.record.source.path.toUtf8().value(), u8"\u65E5\u672C/a.gltf");
		EXPECT_EQ(fx.run(), Staleness::eCurrent);
		EXPECT_EQ(fx.hashCalls, 0u);
	}

	TEST(ChangeDetection, TouchedSameHashRefreshesMtime) {
		auto fx = Fixture {};
		fx.disk.insert_or_assign(u8"a.gltf", std::pair<u64, s64> { 10uLL, 999LL });
		EXPECT_EQ(fx.run(), Staleness::eCurrent);
		EXPECT_EQ(fx.hashCalls, 1u);
		EXPECT_EQ(fx.record.source.mtime, 999LL);
	}

	TEST(ChangeDetection, ContentChanged) {
		auto fx = Fixture {};
		fx.disk.insert_or_assign(u8"a.gltf", std::pair<u64, s64> { 11uLL, 101LL });
		fx.hashes.at(u8"a.gltf").fill(9u);
		EXPECT_EQ(fx.run(), Staleness::eContentChanged);
	}

	TEST(ChangeDetection, DependencyChanged) {
		auto fx = Fixture {};
		fx.disk.insert_or_assign(u8"a.bin", std::pair<u64, s64> { 21uLL, 201LL });
		fx.hashes.at(u8"a.bin").fill(9u);
		EXPECT_EQ(fx.run(), Staleness::eContentChanged);
	}

	TEST(ChangeDetection, TranslatorNewer) {
		auto fx = Fixture {};
		fx.record.translatorVersion = 1u;
		EXPECT_EQ(fx.run(), Staleness::eTranslatorNewer);
	}

	TEST(ChangeDetection, MissingSetsState) {
		auto fx = Fixture {};
		fx.disk.erase(u8"a.bin");
		EXPECT_EQ(fx.run(), Staleness::eSourceMissing);
		EXPECT_EQ(fx.record.state, RecordState::eSourceMissing);
	}

	TEST(ChangeDetection, LockedIsNotMissing) {
		auto fx = Fixture {};
		fx.disk.insert_or_assign(u8"a.gltf", std::pair<u64, s64> { 10uLL, 999LL });
		fx.locked.insert(u8"a.gltf");
		EXPECT_EQ(fx.run(), Staleness::eSourceLocked);
		EXPECT_EQ(fx.record.state, RecordState::eNormal);
	}

	TEST(ChangeDetection, HashFailureNotLockedIsMissing) {
		auto fx = Fixture {};
		fx.disk.insert_or_assign(u8"a.gltf", std::pair<u64, s64> { 10uLL, 999LL });
		fx.hashes.erase(u8"a.gltf");
		EXPECT_EQ(fx.run(), Staleness::eSourceMissing);
		EXPECT_EQ(fx.record.state, RecordState::eNormal);
	}

	TEST(ChangeDetection, UnregisteredTranslatorReadsCurrent) {
		auto fx = Fixture {};
		fx.record.translatorId = "removed";
		EXPECT_EQ(fx.run(), Staleness::eCurrent);
	}

	namespace {
		struct TempFile {
			std::filesystem::path path = std::filesystem::temp_directory_path() / "hg_change_detection_probe.bin";

			explicit TempFile(const String& content_) {
				auto out = std::ofstream { path, std::ios::binary };
				out << content_;
			}

			~TempFile() {
				auto ec = std::error_code {};
				std::filesystem::remove(path, ec);
			}
		};
	}

	TEST(ChangeDetection, StatFileReportsSizeAndMtime) {
		const auto file = TempFile { "abc" };
		const auto path = fs::Path { file.path.native() };
		const auto stat = statFile(path);
		ASSERT_TRUE(stat.has_value());
		EXPECT_EQ(stat->first, 3uLL);
		EXPECT_EQ(stat->second, static_cast<s64>(std::filesystem::last_write_time(file.path).time_since_epoch().count()));
	}

	TEST(ChangeDetection, StatFileMissingIsNone) {
		const auto path = fs::Path { (std::filesystem::temp_directory_path() / "hg_change_detection_absent.bin").native() };
		EXPECT_FALSE(statFile(path).has_value());
	}

	TEST(ChangeDetection, HashFileDigestsContent) {
		const auto file = TempFile { "abc" };
		const auto digest = hashFile(fs::Path { file.path.native() });
		ASSERT_TRUE(digest.has_value());
		EXPECT_EQ(engine::crypto::toHex(digest.value()), "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
	}

	TEST(ChangeDetection, HashFileMissingIsNotLocked) {
		const auto path = fs::Path { (std::filesystem::temp_directory_path() / "hg_change_detection_absent.bin").native() };
		const auto digest = hashFile(path);
		ASSERT_FALSE(digest.has_value());
		EXPECT_FALSE(digest.error().locked);
	}

#if _WIN32
	TEST(ChangeDetection, HashFileLockedReportsSharingViolation) {
		const auto file = TempFile { "abc" };
		// no share mode: any further open of the file is a sharing violation
		const auto handle = ::CreateFileW(file.path.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
		ASSERT_NE(handle, INVALID_HANDLE_VALUE);
		const auto digest = hashFile(fs::Path { file.path.native() });
		::CloseHandle(handle);
		ASSERT_FALSE(digest.has_value());
		EXPECT_TRUE(digest.error().locked);
	}
#endif
}
