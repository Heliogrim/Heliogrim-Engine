#include "pch.h"

/**/

#include "Scratch.hpp"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Windows.h>
#endif

#include <Engine.Common/__macro.hpp>

import Engine.Common;
import Engine.Config;
import Engine.Crypto;
import Engine.Diagnostics;
import Engine.IO.Dispatcher;
import Engine.Resource.Archive;
import Engine.Resource.Blob;
import Engine.Resource.Package;
import Engine.Storage.Action;
import Engine.Storage.Boot;
import Engine.Storage.Package;
import Engine.Storage.Registry;
import Engine.Storage.System;

/**/

using namespace hg::engine::storage::system;
using namespace hg::engine::storage;
using namespace hg::engine::resource;
using namespace hg::engine;
using namespace hg;

namespace StorageModule {
	/** Param: true runs the storage system over the IO thread, false runs it synchronously. */
	class CommitIntegration :
		public testing::TestWithParam<bool> {
	public:
		CommitIntegration() {
			Config cfg {};
			_registry.setup(cfg);
			initActionResolver(_system, _resolver);
			if (GetParam()) {
				_io.start();
				_system.setIo(&_io);
			}

			auto lfsOwned = make_uptr<LocalFileSystemProvider>();
			_lfs = lfsOwned.get();
			_registry.addProvider(::hg::move(lfsOwned));
			_registry.addRepository(_lfs->makeCacheRepository(hg::fs::Path { _scratch.path }));
		}

	public:
		ScratchDir _scratch {};
		io::IoSystem _io {};
		StorageRegistry _registry {};
		StorageActionResolver _resolver {};
		StorageSystem _system { _registry, _resolver };
		ptr<LocalFileSystemProvider> _lfs = nullptr;

		ArchiveGuid _guid = ArchiveGuid::random();

	public:
		[[nodiscard]] Arci<PackageStorage> packageAt(ref<const std::filesystem::path> path_) {
			auto guid = Guid {};
			GuidGenerate(guid);
			auto file = _registry.insert(FileStorageDescriptor { FileUrl { "file+cache"sv, hg::fs::Path { path_ } } });
			return _registry.insert(PackageStorageDescriptor { PackageUrl { clone(guid) }, ::hg::move(file) }).into<PackageStorage>();
		}

		[[nodiscard]] static BufferArchive bufferOf(StringView data_) {
			auto buffer = BufferArchive {};
			buffer.reserve(data_.size());
			buffer.serializeBytes(const_cast<ptr<char>>(data_.data()), data_.size(), ArchiveStreamMode::eStore);
			buffer.setType(ArchiveType::eRaw);
			return buffer;
		}

		[[nodiscard]] auto link(ref<const Arci<PackageStorage>> pack_, ref<const ArchiveGuid> guid_, StringView data_) {
			auto buffer = bufferOf(data_);
			return _system.mutate(
				clone(pack_),
				[&](_Inout_ ref<ReadWritePackage> rwp_) -> bool {
					auto& linked = rwp_.getLinker().add({ .type = ArchiveType::eUndefined, .guid = guid_ });
					linked.changes.emplace_back(resource::package::ArchiveDeltaAdd { .where = streamoff {}, .sizedData = buffer });
					return true;
				}
			);
		}

		[[nodiscard]] auto rewrite(ref<const Arci<PackageStorage>> pack_, ref<const ArchiveGuid> guid_, StringView data_) {
			auto buffer = bufferOf(data_);
			return _system.mutate(
				clone(pack_),
				[&](_Inout_ ref<ReadWritePackage> rwp_) -> bool {
					auto linked = rwp_.getLinker()[guid_];
					linked->changes.emplace_back(
						resource::package::ArchiveDeltaReplace { .where = streamoff {}, .byteCount = linked->data.size, .withSizedData = buffer }
					);
					return true;
				}
			);
		}

		[[nodiscard]] std::string read(ref<const Arci<PackageStorage>> pack_, ref<const ArchiveGuid> guid_) {
			auto bytes = std::string {};
			auto arch = _registry.insert(ArchiveStorageDescriptor { ArchiveUrl { guid_ }, clone(pack_).into<IStorage>() }).into<
				ArchiveStorage>();
			const auto result = _system.query(
				::hg::move(arch),
				[&](_In_ ref<StorageReadonlyArchive> arch_) {
					bytes.resize(static_cast<size_t>(arch_.totalSize()));
					arch_.seek(0);
					arch_.serializeBytes(bytes.data(), bytes.size(), ArchiveStreamMode::eLoad);
				}
			);
			EXPECT_TRUE(result.has_value());
			return bytes;
		}

		[[nodiscard]] static std::string fileBytes(ref<const std::filesystem::path> path_) {
			auto in = std::ifstream { path_, std::ios::binary };
			return std::string { std::istreambuf_iterator<char> { in }, std::istreambuf_iterator<char> {} };
		}

		/**/

		[[nodiscard]] static u32 crcOf(const char* data_, const size_t size_) {
			return engine::crypto::crc32Of(std::span<const _::byte> { reinterpret_cast<const _::byte*>(data_), size_ });
		}

		/** A v1 file: archive `a_` (64 KiB of 'a') then archive `b_` (192 KiB of 'b'), index, footer with the whole-file crc. */
		[[nodiscard]] static std::string makeV1Image(ref<const ArchiveGuid> a_, ref<const ArchiveGuid> b_) {
			constexpr auto aSize = 64uz * 1024uz;
			constexpr auto bSize = 192uz * 1024uz;
			constexpr auto headerSize = sizeof(PackageHeader);
			constexpr auto indexSize = 2uz * sizeof(resource::package::Indexed);

			auto raw = std::string(headerSize + aSize + bSize + indexSize + sizeof(PackageFooter), '\0');
			auto header = PackageHeader {
				.magicBytes = PackageMagicBytes,
				.magicVersion = PackageMagicVersion[0],
				.endianness = PackageEndianness::eBigEndian,
				.version = 1uLL,
				.guid = {},
				.compression = PackageCompression::eNone,
				.__reserved__ = {},
				.packageSize = aSize + bSize + indexSize,
				.inflatedSize = 0uLL,
				.indexOffset = headerSize + aSize + bSize,
				.indexSize = indexSize,
				.metaOffset = headerSize + aSize + bSize + indexSize,
				.metaSize = 0uLL,
				.compDataOffset = headerSize + aSize + bSize + indexSize,
				.compDataSize = 0uLL
			};
			std::memcpy(raw.data(), &header, headerSize);
			std::memset(raw.data() + headerSize, 'a', aSize);
			std::memset(raw.data() + headerSize + aSize, 'b', bSize);

			auto slot = 0uz;
			for (const auto& [offset, size, guid] : { std::tuple { 0uz, aSize, a_ }, std::tuple { aSize, bSize, b_ } }) {
				auto indexed = resource::package::Indexed {};
				indexed.data.offset = static_cast<streamoff>(offset);
				indexed.data.size = static_cast<streamsize>(size);
				indexed.header.type = ArchiveType::eRaw;
				indexed.header.guid = guid;
				std::memcpy(raw.data() + header.indexOffset + (slot++) * sizeof(indexed), &indexed, sizeof(indexed));
			}

			auto footer = PackageFooter {
				.crc32 = {},
				.__reserved__ = {},
				.magicBytes = PackageMagicBytes,
				.magicVersion = PackageMagicVersion[0],
				.endianess = PackageEndianness::eBigEndian
			};
			std::memcpy(raw.data() + headerSize + header.packageSize, &footer, sizeof(footer));
			const u32 value = crcOf(raw.data(), headerSize + header.packageSize);
			const u64 stored = std::endian::native == std::endian::little ? std::byteswap(value) : value;
			std::memcpy(raw.data() + headerSize + header.packageSize, &stored, sizeof(stored));
			return raw;
		}

		static void writeFile(ref<const std::filesystem::path> path_, ref<const std::string> bytes_) {
			auto out = std::ofstream { path_, std::ios::binary | std::ios::trunc };
			out.write(bytes_.data(), static_cast<std::streamsize>(bytes_.size()));
		}

		[[nodiscard]] static u8 versionOf(ref<const std::string> bytes_) {
			auto slot = PackageSlot {};
			std::memcpy(&slot, bytes_.data(), sizeof(slot));
			return static_cast<u8>(slot.header.version);
		}

		/** Creates a v2 file holding `a_` and `b_`, then rewrites the type byte of `a_` in the active index to 0x7E (crcs resealed). */
		void makeUnknownTypePackage(ref<const std::filesystem::path> path_, ref<const ArchiveGuid> a_, ref<const ArchiveGuid> b_) {
			{
				auto pack = packageAt(path_);
				ASSERT_TRUE(link(pack, a_, "aaaa"sv).has_value());
				ASSERT_TRUE(link(pack, b_, "bbbb"sv).has_value());
			}

			auto bytes = fileBytes(path_);
			auto slots = std::array<PackageSlot, 2> {};
			for (auto i = 0uz; i < 2uz; ++i) {
				std::memcpy(&slots[i], bytes.data() + i * packageSlotSize, sizeof(PackageSlot));
			}
			const auto active = slots[1].sequence > slots[0].sequence ? 1uz : 0uz;
			auto slot = slots[active];

			const auto count = slot.header.indexSize / sizeof(resource::package::IndexedV2);
			ASSERT_GE(count, 2uz);
			for (auto i = 0uz; i < count; ++i) {
				auto* at = bytes.data() + slot.header.indexOffset + i * sizeof(resource::package::IndexedV2);
				auto entry = resource::package::IndexedV2 {};
				std::memcpy(&entry, at, sizeof(entry));
				if (entry.entry.header.guid == a_) {
					entry.entry.header.type = static_cast<ArchiveType>(0x7E);
					std::memcpy(at, &entry, sizeof(entry));
				}
			}
			slot.indexCrc32 = crcOf(bytes.data() + slot.header.indexOffset, slot.header.indexSize);
			slot.crc32 = storage::package::computeSlotCrc(slot);
			std::memcpy(bytes.data() + active * packageSlotSize, &slot, sizeof(slot));
			writeFile(path_, bytes);
		}

		[[nodiscard]] static bool hasTemp(ref<const std::filesystem::path> dir_) {
			for (const auto& entry : std::filesystem::directory_iterator { dir_ }) {
				if (entry.path().extension() == ::hg::engine::io::temp_suffix) {
					return true;
				}
			}
			return false;
		}
	};

	#if defined(_WIN32)
	TEST_P(CommitIntegration, LockedPackageReturnsCommitError) {
		const auto path = _scratch.path / "locked.imp";
		auto pack = packageAt(path);
		ASSERT_TRUE(link(pack, _guid, "old"sv).has_value());
		const auto before = fileBytes(path);

		const auto lock = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
		ASSERT_NE(lock, INVALID_HANDLE_VALUE);
		auto failed = rewrite(pack, _guid, "new"sv);
		::CloseHandle(lock);

		ASSERT_FALSE(failed.has_value());
		ASSERT_TRUE(failed.error().is<io::CommitError>());
		const auto& error = failed.error().as<io::CommitError>();
		EXPECT_TRUE(error.kind == io::CommitError::Kind::eLocked || error.kind == io::CommitError::Kind::eAccessDenied);
		EXPECT_FALSE(error.path.empty());
		EXPECT_EQ(fileBytes(path), before);
		EXPECT_EQ(read(pack, _guid), "old");

		ASSERT_TRUE(rewrite(pack, _guid, "new"sv).has_value());
		EXPECT_EQ(read(pack, _guid), "new");
	}

	TEST_P(CommitIntegration, ReaderHandleOldQueryNew) {
		const auto path = _scratch.path / "reader.imp";
		auto pack = packageAt(path);
		ASSERT_TRUE(link(pack, _guid, "old-bytes"sv).has_value());
		const auto before = fileBytes(path);

		const auto reader = ::CreateFileW(
			path.c_str(),
			GENERIC_READ,
			FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
			nullptr,
			OPEN_EXISTING,
			0,
			nullptr
		);
		ASSERT_NE(reader, INVALID_HANDLE_VALUE);
		const auto done = rewrite(pack, _guid, "new-bytes"sv);

		auto seen = std::string(before.size() + 64uz, '\0');
		DWORD got = 0;
		const auto ok = ::ReadFile(reader, seen.data(), static_cast<DWORD>(seen.size()), &got, nullptr);
		::CloseHandle(reader);
		seen.resize(got);

		ASSERT_TRUE(done.has_value());
		EXPECT_TRUE(ok);
		EXPECT_EQ(seen, before);
		EXPECT_EQ(read(pack, _guid), "new-bytes");
	}

	TEST_P(CommitIntegration, FailedCreationLeavesNoUnparsableFile) {
		const auto path = _scratch.path / "created.imp";
		std::ofstream { path, std::ios::binary | std::ios::trunc }.close();

		const auto lock = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
		ASSERT_NE(lock, INVALID_HANDLE_VALUE);
		auto pack = packageAt(path);
		auto failed = link(pack, _guid, "first"sv);
		::CloseHandle(lock);

		ASSERT_FALSE(failed.has_value());
		EXPECT_TRUE(failed.error().is<io::CommitError>());
		EXPECT_EQ(std::filesystem::file_size(path), 0uLL);
		EXPECT_FALSE(hasTemp(_scratch.path));
	}

	TEST_P(CommitIntegration, ArchiveMutateLockedThenSucceeds) {
		const auto path = _scratch.path / "archmut.imp";
		auto pack = packageAt(path);
		ASSERT_TRUE(link(pack, _guid, "old"sv).has_value());
		const auto before = fileBytes(path);

		auto arch = _registry.insert(ArchiveStorageDescriptor { ArchiveUrl { _guid }, clone(pack).into<IStorage>() }).into<ArchiveStorage>();
		const auto store = [&](StringView data_) {
			return _system.mutate(
				clone(arch),
				[&](_Inout_ ref<Archive> archive_) {
					archive_.seek(0);
					archive_.serializeBytes(const_cast<ptr<char>>(data_.data()), data_.size(), ArchiveStreamMode::eStore);
				}
			);
		};

		const auto lock = ::CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
		ASSERT_NE(lock, INVALID_HANDLE_VALUE);
		auto failed = store("new"sv);
		::CloseHandle(lock);

		ASSERT_FALSE(failed.has_value());
		ASSERT_TRUE(failed.error().is<io::CommitError>());
		EXPECT_EQ(fileBytes(path), before);
		EXPECT_EQ(read(pack, _guid), "old");

		ASSERT_TRUE(store("new"sv).has_value());
		EXPECT_EQ(read(pack, _guid), "new");
	}
	#endif

	TEST_P(CommitIntegration, ManyPackagesInParallelStress) {
		constexpr auto packages = 8uz;
		constexpr auto rounds = 20uz;
		auto packs = Vector<Arci<PackageStorage>> {};
		auto guids = Vector<ArchiveGuid> {};
		for (auto i = 0uz; i < packages; ++i) {
			packs.push_back(packageAt(_scratch.path / std::format("many{}.imp", i)));
			guids.push_back(ArchiveGuid::random());
			ASSERT_TRUE(link(packs.back(), guids.back(), "00000000"sv).has_value());
		}

		auto failures = std::atomic_size_t { 0uz };
		auto workers = Vector<std::thread> {};
		for (auto i = 0uz; i < packages; ++i) {
			workers.emplace_back([&, i] {
				for (auto round = 1uz; round <= rounds; ++round) {
					if (not rewrite(packs[i], guids[i], std::format("{:08}", round * 10uz + i)).has_value()) {
						failures.fetch_add(1uz);
					}
				}
			});
		}
		for (auto& worker : workers) {
			worker.join();
		}

		EXPECT_EQ(failures.load(), 0uz);
		for (auto i = 0uz; i < packages; ++i) {
			EXPECT_EQ(read(packs[i], guids[i]), std::format("{:08}", rounds * 10uz + i));
		}
		EXPECT_FALSE(hasTemp(_scratch.path));
	}

	TEST_P(CommitIntegration, TwoPackagesInParallel) {
		auto first = packageAt(_scratch.path / "first.imp");
		auto second = packageAt(_scratch.path / "second.imp");
		const auto guidB = ArchiveGuid::random();

		bool okA = false;
		bool okB = false;
		auto a = std::thread { [&] { okA = link(first, _guid, "alpha"sv).has_value(); } };
		auto b = std::thread { [&] { okB = link(second, guidB, "beta"sv).has_value(); } };
		a.join();
		b.join();

		EXPECT_TRUE(okA);
		EXPECT_TRUE(okB);
		EXPECT_EQ(read(first, _guid), "alpha");
		EXPECT_EQ(read(second, guidB), "beta");
	}

	TEST_P(CommitIntegration, DiagnosticRendersSto0004) {
		const auto text = diag::render(
			storage::package::toDiagnostic(io::CommitError { .kind = io::CommitError::Kind::eDiskFull, .path = "x.imp" }, "x.imp")
		);
		EXPECT_NE(text.find("STO0004"), String::npos) << text;
		EXPECT_NE(text.find("disk-full"), String::npos) << text;
	}

	TEST_P(CommitIntegration, V1MigratesThenAppends) {
		const auto path = _scratch.path / "v1.imp";
		const auto other = ArchiveGuid::random();
		writeFile(path, makeV1Image(_guid, other));
		auto pack = packageAt(path);
		EXPECT_EQ(read(pack, _guid), std::string(64uz * 1024uz, 'a'));

		const auto first = std::string(64uz * 1024uz, '1');
		ASSERT_TRUE(rewrite(pack, _guid, first).has_value());
		const auto afterReplace = fileBytes(path);
		EXPECT_EQ(versionOf(afterReplace), 2u);
		EXPECT_EQ(read(pack, _guid), first);
		EXPECT_EQ(read(pack, other), std::string(192uz * 1024uz, 'b'));

		const auto second = std::string(64uz * 1024uz, '2');
		ASSERT_TRUE(rewrite(pack, _guid, second).has_value());
		const auto afterAppend = fileBytes(path);
		EXPECT_EQ(afterAppend.compare(packageContentBaseV2, afterReplace.size() - packageContentBaseV2, afterReplace, packageContentBaseV2), 0) << "append rewrote content bytes";
		EXPECT_GE(afterAppend.size(), afterReplace.size() + second.size());
		EXPECT_LT(afterAppend.size(), afterReplace.size() + second.size() + 4096uz);
		EXPECT_EQ(read(pack, _guid), second);
		EXPECT_EQ(read(pack, other), std::string(192uz * 1024uz, 'b'));

		auto reopened = packageAt(path);
		EXPECT_EQ(read(reopened, _guid), second);
		EXPECT_EQ(read(reopened, other), std::string(192uz * 1024uz, 'b'));
	}

	TEST_P(CommitIntegration, UnknownTypeQueryFailsCommitRefused) {
		const auto path = _scratch.path / "unknown.imp";
		const auto other = ArchiveGuid::random();
		ASSERT_NO_FATAL_FAILURE(makeUnknownTypePackage(path, _guid, other));
		const auto before = fileBytes(path);

		auto pack = packageAt(path);
		auto arch = _registry.insert(ArchiveStorageDescriptor { ArchiveUrl { _guid }, clone(pack).into<IStorage>() }).into<ArchiveStorage>();
		const auto unavailable = _system.query(::hg::move(arch), [](_In_ ref<StorageReadonlyArchive>) {});
		EXPECT_FALSE(unavailable.has_value());
		EXPECT_EQ(read(pack, other), "bbbb");

		auto refused = rewrite(pack, other, "cccc"sv);
		ASSERT_FALSE(refused.has_value());
		ASSERT_TRUE(refused.error().is<io::CommitError>());
		EXPECT_EQ(refused.error().as<io::CommitError>().kind, io::CommitError::Kind::eRefused);
		EXPECT_EQ(fileBytes(path), before);
		EXPECT_FALSE(hasTemp(_scratch.path));
	}

	TEST_P(CommitIntegration, DiagnosticRendersRefused) {
		const auto path = _scratch.path / "refused.imp";
		const auto other = ArchiveGuid::random();
		ASSERT_NO_FATAL_FAILURE(makeUnknownTypePackage(path, _guid, other));

		auto pack = packageAt(path);
		auto refused = rewrite(pack, other, "cccc"sv);
		ASSERT_FALSE(refused.has_value());
		ASSERT_TRUE(refused.error().is<io::CommitError>());

		const auto text = diag::render(storage::package::toDiagnostic(refused.error().as<io::CommitError>(), "refused.imp"));
		EXPECT_NE(text.find("SER0013"), String::npos) << text;
	}

	INSTANTIATE_TEST_SUITE_P(
		,
		CommitIntegration,
		testing::Bool(),
		[](ref<const testing::TestParamInfo<bool>> info_) { return info_.param ? "Io" : "Sync"; }
	);
}
