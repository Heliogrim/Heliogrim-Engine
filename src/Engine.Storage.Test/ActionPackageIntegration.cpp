#include "pch.h"

/**/

#include <Engine.Storage.Package.Support/V2Image.hpp>

#include "IntegrationFixture.hpp"

/**/

import Engine.Common;
import Engine.Config;
import Engine.IO.Dispatcher;
import Engine.Resource.Archive;
import Engine.Resource.Blob;
import Engine.Resource.Package;
import Engine.Storage.Package;
import Engine.Storage.Action;
import Engine.Storage.Registry;
import Engine.Storage.System;

/**/

using namespace hg::engine::storage::system;
using namespace hg::engine::storage;
using namespace hg::engine::resource;
using namespace hg;

/**/

namespace StorageModule {
	static auto preparePrimaryStorage(
		_Inout_ ref<MutationIntegrationFixture> self_,
		_In_ cref<Guid> memGuid_
	) {
		auto memUrl = MemoryUrl { clone(memGuid_) };
		constexpr auto requestSize = 16384uLL;
		constexpr auto properties = MemoryProperty::eUndefined;

		/**/

		auto descriptor = MemoryStorageDescriptor { ::hg::move(memUrl), requestSize, properties };
		auto memStorage = self_._registry.insert(::hg::move(descriptor));
		ASSERT_NE(memStorage, nullptr);
	}

	static auto preparePackageStorage(
		_Inout_ ref<MutationIntegrationFixture> self_,
		_In_ cref<Guid> memGuid_,
		_In_ cref<Guid> packGuid_
	) {
		auto packUrl = PackageUrl { clone(packGuid_) };
		auto memStore = self_._registry.findStorageByUrl(MemoryUrl { clone(memGuid_) });

		/**/

		auto descriptor = PackageStorageDescriptor { ::hg::move(packUrl), ::hg::move(memStore) };
		auto packStorage = self_._registry.insert(::hg::move(descriptor));
		ASSERT_NE(packStorage, nullptr);
	}

	static auto insertionTest(
		IStorageRegistry& registry_,
		const PackageGuid& packGuid_,
		const ArchiveGuid& initialArchiveGuid_,
		auto& initialArchiveData_,
		const StorageSystem& system_
	) {
		auto packStore = registry_.findStorageByUrl(PackageUrl { clone(packGuid_) });
		ASSERT_NE(packStore, nullptr);

		auto initialArchive = BufferArchive {};
		initialArchive.reserve(initialArchiveData_.size());
		initialArchive.serializeBytes(
			const_cast<char*>(initialArchiveData_.data()),
			initialArchiveData_.size(),
			ArchiveStreamMode::eStore
		);
		initialArchive.setType(ArchiveType::eRaw);

		system_.mutate(
			::hg::move(packStore).into<PackageStorage>(),
			[&initialArchive, &initialGuid = initialArchiveGuid_](_Inout_ ref<ReadWritePackage> rwp_) -> bool {
				auto& linked = rwp_.getLinker().add({ .type = ArchiveType::eUndefined, .guid = initialGuid });
				linked.changes.emplace_back(
					::hg::engine::resource::package::ArchiveDeltaAdd {
						.where = streamoff {},
						.sizedData = initialArchive
					}
				);
				return true;
			}
		);
	}

	/**
	 * The sealed footer checksum has to equal the checksum recomputed over the stored bytes
	 */
	static void expectSealedChecksum(const StorageSystem& system_, mref<Arci<IStorage>> packStore_) {
		auto backing = static_cast<ref<const ISecondaryStorage>>(*packStore_).getBacking();
		system_.query(
			::hg::move(backing),
			[](_In_ ref<const Blob> blob_) {
				auto opened = ::hg::engine::storage::package::reconstruct_readonly_package(blob_);
				ASSERT_TRUE(opened.has_value());

				EXPECT_TRUE(::hg::engine::storage::package::verify_package_archives(blob_, opened.value().getLinker()).has_value());
			}
		);
	}

	static auto validateInsertionTest(
		IStorageRegistry& registry_,
		const PackageGuid& packGuid_,
		const StorageSystem& system_,
		const ArchiveGuid& initialArchiveGuid_,
		const auto& initialArchiveSize_,
		const auto& initialArchiveData_
	) {
		auto packStore = registry_.findStorageByUrl(PackageUrl { clone(packGuid_) });
		ASSERT_NE(packStore, nullptr);
		expectSealedChecksum(system_, clone(packStore));

		system_.query(
			::hg::move(packStore).into<PackageStorage>(),
			[
				&initialGuid = initialArchiveGuid_, initialArchiveSize_, initialArchiveData_
			](_In_ cref<ReadonlyPackage> rp_) {

				ASSERT_GE(rp_.getHeader().packageSize, initialArchiveSize_);
				ASSERT_GE(rp_.getHeader().indexSize, sizeof(::hg::engine::resource::package::IndexedV2));


				/**/

				const auto& linker = rp_.getLinker();

				EXPECT_EQ(linker.count(), 1uLL);
				// v2 body: archives, one index entry each, then meta and comp data.
				constexpr auto entrySize = sizeof(::hg::engine::resource::package::IndexedV2);
				EXPECT_EQ(static_cast<u64>(linker.computeArchiveSize()), static_cast<u64>(initialArchiveSize_));
				EXPECT_EQ(rp_.getHeader().indexSize, linker.count() * entrySize);
				EXPECT_EQ(
					rp_.getHeader().packageSize,
					linker.computeArchiveSize() + linker.count() * entrySize + rp_.getHeader().metaSize + rp_.getHeader().compDataSize
				);
				EXPECT_TRUE(linker.contains(initialGuid));

				/**/

				auto linked = linker.get(initialGuid);
				ASSERT_TRUE(linked.has_value());

				EXPECT_EQ(linked->header.guid, initialGuid);
				EXPECT_EQ(linked->header.type, ArchiveType::eRaw);

				/**/

				constexpr auto contentOffset = ::hg::engine::resource::packageContentBaseV2;
				auto archive = StorageReadonlyArchive {
					linker.getStorage(),
					static_cast<streamoff>(contentOffset + linked->data.offset),
					linked->data.size
				};
				ASSERT_EQ(archive.totalSize(), initialArchiveSize_);

				for (const auto& ch : initialArchiveData_) {
					char ac {};
					archive >> ac;
					EXPECT_EQ(ch, ac);
				}
			}
		);
	}

	static auto replaceTest(
		IStorageRegistry& registry_,
		const PackageGuid& packGuid_,
		const auto& replaceArchiveData_,
		const StorageSystem& system_,
		const ArchiveGuid& initialArchiveGuid_
	) {
		auto packStore = registry_.findStorageByUrl(PackageUrl { clone(packGuid_) });
		ASSERT_NE(packStore, nullptr);

		auto replaceArchive = BufferArchive {};
		replaceArchive.reserve(replaceArchiveData_.size());
		replaceArchive.serializeBytes(
			const_cast<char*>(replaceArchiveData_.data()),
			replaceArchiveData_.size(),
			ArchiveStreamMode::eStore
		);
		replaceArchive.setType(ArchiveType::eSerializedStructure);

		system_.mutate(
			::hg::move(packStore).into<PackageStorage>(),
			[&replaceArchive, &initialGuid = initialArchiveGuid_](_Inout_ ref<ReadWritePackage> rwp_) {

				auto linked = rwp_.getLinker().get(initialGuid);
				ASSERT_TRUE(linked.has_value());

				linked->changes.emplace_back(
					::hg::engine::resource::package::ArchiveDeltaReplace {
						.where = streamoff {},
						.byteCount = static_cast<streamsize>(replaceArchive.size()),
						.withSizedData = replaceArchive
					}
				);
			}
		);
	}

	static auto validateReplaceTest(
		const IStorageRegistry& registry_,
		const PackageGuid& packGuid_,
		const StorageSystem& system_,
		const ArchiveGuid& initialArchiveGuid_,
		const auto& replaceArchiveSize_,
		const auto& replaceArchiveData_
	) {
		auto packStore = registry_.findStorageByUrl(PackageUrl { clone(packGuid_) });
		ASSERT_NE(packStore, nullptr);
		expectSealedChecksum(system_, clone(packStore));

		system_.query(
			::hg::move(packStore).into<PackageStorage>(),
			[
				&initialGuid = initialArchiveGuid_, replaceArchiveSize_, replaceArchiveData_
			](_In_ ref<const ReadonlyPackage> rp_) {

				ASSERT_GE(rp_.getHeader().packageSize, replaceArchiveSize_);
				ASSERT_GE(rp_.getHeader().indexSize, sizeof(::hg::engine::resource::package::IndexedV2));


				/**/

				const auto& linker = rp_.getLinker();

				EXPECT_EQ(linker.count(), 1uLL);
				// v2 body: archives, one index entry each, then meta and comp data.
				constexpr auto entrySize = sizeof(::hg::engine::resource::package::IndexedV2);
				EXPECT_EQ(static_cast<u64>(linker.computeArchiveSize()), static_cast<u64>(replaceArchiveSize_));
				EXPECT_EQ(rp_.getHeader().indexSize, linker.count() * entrySize);
				EXPECT_EQ(
					rp_.getHeader().packageSize,
					linker.computeArchiveSize() + linker.count() * entrySize + rp_.getHeader().metaSize + rp_.getHeader().compDataSize
				);
				EXPECT_TRUE(linker.contains(initialGuid));

				/**/

				auto linked = linker.get(initialGuid);
				ASSERT_TRUE(linked.has_value());

				EXPECT_EQ(linked->header.guid, initialGuid);
				EXPECT_EQ(linked->header.type, ArchiveType::eSerializedStructure);

				/**/

				constexpr auto contentOffset = ::hg::engine::resource::packageContentBaseV2;
				auto archive = StorageReadonlyArchive {
					linker.getStorage(),
					static_cast<streamoff>(contentOffset + linked->data.offset),
					linked->data.size
				};
				ASSERT_EQ(archive.totalSize(), replaceArchiveSize_);

				for (const auto& ch : replaceArchiveData_) {
					char ac {};
					archive >> ac;
					EXPECT_EQ(ch, ac);
				}
			}
		);
	}

	static auto removeTest(
		const IStorageRegistry& registry_,
		const PackageGuid& packGuid_,
		const StorageSystem& system_,
		const auto& initialArchiveGuid_
	) {
		auto packStore = registry_.findStorageByUrl(PackageUrl { clone(packGuid_) });
		ASSERT_NE(packStore, nullptr);

		system_.mutate(
			::hg::move(packStore).into<PackageStorage>(),
			[&initialGuid = initialArchiveGuid_](_Inout_ ref<ReadWritePackage> rwp_) {

				auto linked = rwp_.getLinker().get(initialGuid);
				ASSERT_TRUE(linked.has_value());

				linked->changes.emplace_back(
					::hg::engine::resource::package::ArchiveDeltaDrop {
						.where = streamoff {},
						.byteCount = linked->data.size
					}
				);
			}
		);
	}

	static auto validateRemoveTest(
		const IStorageRegistry& registry_,
		const PackageGuid& packGuid_,
		const StorageSystem& system_,
		const auto& initialArchiveGuid_
	) {
		auto packStore = registry_.findStorageByUrl(PackageUrl { clone(packGuid_) });
		ASSERT_NE(packStore, nullptr);
		expectSealedChecksum(system_, clone(packStore));

		system_.query(
			::hg::move(packStore).into<PackageStorage>(),
			[&initialGuid = initialArchiveGuid_](_In_ ref<const ReadonlyPackage> rp_) {

				ASSERT_EQ(rp_.getHeader().packageSize, 0uLL);
				ASSERT_GE(rp_.getHeader().indexSize, 0uLL);


				/**/

				const auto& linker = rp_.getLinker();

				EXPECT_EQ(linker.count(), 0uLL);
				EXPECT_EQ(linker.computeArchiveSize(), 0uLL);
				EXPECT_EQ(rp_.getHeader().indexSize, 0uLL);
				EXPECT_FALSE(linker.contains(initialGuid));
			}
		);
	}

	TEST_F(MutationIntegrationFixture, MultiStepPackageDirectCycle) {

		auto memGuid = Guid {};
		GuidGenerate(memGuid);

		auto packGuid = Guid {};
		GuidGenerate(packGuid);

		const auto initial_archive_guid = ArchiveGuid::random();
		constexpr auto initial_archive_data = StringView { "Initial Archive Data"sv };
		constexpr auto initial_archive_size = initial_archive_data.size();

		constexpr auto replace_archive_data = StringView { "Replace Archive Data"sv };
		constexpr auto replace_archive_size = replace_archive_data.size();

		/**/

		preparePrimaryStorage(*this, memGuid);
		preparePackageStorage(*this, memGuid, packGuid);

		/* I : Insertion testing */

		insertionTest(_registry, packGuid, initial_archive_guid, initial_archive_data, _system);

		/* I : Validating insertion */

		validateInsertionTest(_registry, packGuid, _system, initial_archive_guid, initial_archive_size, initial_archive_data);

		/* II : Replace initial data testing */

		replaceTest(_registry, packGuid, replace_archive_data, _system, initial_archive_guid);

		/* II : Validating replacement */

		validateReplaceTest(_registry, packGuid, _system, initial_archive_guid, replace_archive_size, replace_archive_data);

		/* III : Removing replace data testing */

		removeTest(_registry, packGuid, _system, initial_archive_guid);

		/* III : Validating removal */

		validateRemoveTest(_registry, packGuid, _system, initial_archive_guid);
	}

	[[nodiscard]] static Arci<IStorage> makeMemoryStorage(ref<MutationIntegrationFixture> self_) {
		auto guid = Guid {};
		GuidGenerate(guid);
		auto storage = self_._registry.insert(MemoryStorageDescriptor { MemoryUrl { ::hg::move(guid) }, 9216uLL, MemoryProperty::eUndefined });
		return storage;
	}

	[[nodiscard]] static Arci<PackageStorage> makePackageStorage(ref<MutationIntegrationFixture> self_) {
		auto guid = Guid {};
		GuidGenerate(guid);
		auto memory = self_._registry.insert(MemoryStorageDescriptor { MemoryUrl { ::hg::move(guid) }, 9216uLL, MemoryProperty::eUndefined });
		auto package = self_._system.requestPackage(RequestPackageStorageOptions { .storage = ::hg::move(memory).into<MemoryStorage>() });
		EXPECT_TRUE(package.has_value());
		return package.value();
	}

	[[nodiscard]] static BufferArchive typedBuffer(const ArchiveType type_) {
		auto data = BufferArchive {};
		const auto payload = StringView { "typed payload" };
		data.reserve(payload.size());
		data.serializeBytes(const_cast<ptr<char>>(payload.data()), payload.size(), ArchiveStreamMode::eStore);
		data.setType(type_);
		return data;
	}

	/** Reopens the package from its backing bytes and reads the indexed type */
	[[nodiscard]] static ArchiveType reopenedType(ref<MutationIntegrationFixture> self_, ref<const Arci<PackageStorage>> package_, ref<const ArchiveGuid> guid_) {
		auto type = ArchiveType::eUndefined;
		self_._system.query(
			static_cast<ref<const ISecondaryStorage>>(*package_).getBacking(),
			[&](_In_ ref<const Blob> blob_) {
				auto opened = ::hg::engine::storage::package::reconstruct_readonly_package(blob_);
				ASSERT_TRUE(opened.has_value());
				auto linked = opened.value().getLinker().get(guid_);
				ASSERT_TRUE(linked.has_value());
				type = linked->header.type;
			}
		);
		return type;
	}

	TEST_F(MutationIntegrationFixture, PackageIndexAddKeepsArchiveType) {
		auto package = makePackageStorage(*this);
		auto layout = typedBuffer(ArchiveType::eSerializedLayout);
		auto structure = typedBuffer(ArchiveType::eSerializedStructure);

		auto first = _system.addArchiveToPackage(clone(package), layout);
		auto second = _system.addArchiveToPackage(clone(package), structure);
		ASSERT_TRUE(first.has_value());
		ASSERT_TRUE(second.has_value());

		EXPECT_EQ(reopenedType(*this, package, first.value()->getArchiveGuid()), ArchiveType::eSerializedLayout);
		EXPECT_EQ(reopenedType(*this, package, second.value()->getArchiveGuid()), ArchiveType::eSerializedStructure);
	}

	TEST_F(MutationIntegrationFixture, PackArchiveLinksIndexedType) {
		auto package = makePackageStorage(*this);
		auto raw = typedBuffer(ArchiveType::eRaw);
		auto added = _system.addArchiveToPackage(clone(package), raw);
		ASSERT_TRUE(added.has_value());

		// Note: Rewrites the archive through the pack mutation, which has to keep the indexed type.
		const auto payload = StringView { "rewritten" };
		const auto stored = _system.mutate(
			clone(added.value()),
			[&](_Inout_ ref<Archive> archive_) {
				archive_.seek(0);
				archive_.serializeBytes(const_cast<ptr<char>>(payload.data()), payload.size(), ArchiveStreamMode::eStore);
			}
		);
		ASSERT_TRUE(stored.has_value());

		EXPECT_EQ(reopenedType(*this, package, added.value()->getArchiveGuid()), ArchiveType::eRaw);
	}

	TEST_F(MutationIntegrationFixture, PackArchiveRefusesUnknownArchiveType) {
		// Note: The commit path refuses to write unknown types, so the package comes from a crafted v2 image.
		const auto guid = ArchiveGuid::random();
		const auto archives = std::vector<::hg::test::V2Archive> { { guid, static_cast<ArchiveType>(0x42u), ::hg::test::V2Bytes(16uz) } };
		auto image = ::hg::test::buildV2Image({ archives.data(), archives.size() }, 3uLL, 0uLL);

		auto memory = makeMemoryStorage(*this);
		const auto package = _system.requestPackage(RequestPackageStorageOptions { .storage = clone(memory).into<MemoryStorage>() });
		ASSERT_TRUE(package.has_value());

		// Note: The image replaces the renewed package bytes; its header carries no package guid, so it cannot be requested directly.
		const auto written = _system.mutate(
			clone(memory),
			[&image](_In_ ref<Blob> blob_) {
				return blob_.write(0, std::span<_::byte> { image.data(), image.size() }).size() == image.size();
			}
		);
		ASSERT_TRUE(written.has_value());
		ASSERT_TRUE(written.value());

		auto added = _registry.insert(ArchiveStorageDescriptor { ArchiveUrl { guid }, clone(package.value()).into<IStorage>() });
		ASSERT_NE(added, nullptr);

		const auto stored = _system.mutate(clone(added).into<ArchiveStorage>(), [](_Inout_ ref<Archive>) {});

		ASSERT_FALSE(stored.has_value());
		ASSERT_TRUE(stored.error().is<engine::storage::AccessError>());
		EXPECT_NE(String { stored.error().as<engine::storage::AccessError>().what() }.find("Archive type is unknown"), String::npos);
	}

	TEST_F(MutationIntegrationFixture, RequestPackageRenewsEmptyStorage) {
		auto memory = makeMemoryStorage(*this);
		const auto package = _system.requestPackage(RequestPackageStorageOptions { .storage = clone(memory).into<MemoryStorage>() });
		ASSERT_TRUE(package.has_value());
		EXPECT_NE(package.value(), nullptr);
	}

	TEST_F(MutationIntegrationFixture, RequestPackageRecoversSealedPackage) {
		auto memory = makeMemoryStorage(*this);
		const auto archiveGuid = ArchiveGuid::random();
		const auto written = _system.mutate(
			clone(memory),
			[&archiveGuid](_In_ ref<Blob> blob_) {
				auto package = ::hg::engine::storage::package::make_read_write_package(blob_);
				auto data = BufferArchive {};
				auto payload = StringView { "recover me" };
				data.serializeBytes(const_cast<char*>(payload.data()), payload.size(), ArchiveStreamMode::eStore);
				data.setType(ArchiveType::eRaw);
				auto& linked = package.getLinker().add({ .type = ArchiveType::eUndefined, .guid = archiveGuid });
				linked.changes.emplace_back(::hg::engine::resource::package::ArchiveDeltaAdd { .where = streamoff {}, .sizedData = data });
				return ::hg::engine::storage::package::commit_package_changes(package).has_value();
			}
		);
		ASSERT_TRUE(written.has_value());
		ASSERT_TRUE(written.value());

		const auto package = _system.requestPackage(RequestPackageStorageOptions { .storage = clone(memory).into<MemoryStorage>() });
		ASSERT_TRUE(package.has_value());
		EXPECT_NE(_registry.findStorageByUrl(ArchiveUrl { archiveGuid }), nullptr);

		auto referrers = Vector<Arci<IStorage>> {};
		_registry.findReferrerStorages(clone(PackageScheme), memory, referrers);
		EXPECT_EQ(referrers.size(), 1uLL);
	}

	TEST_F(MutationIntegrationFixture, MemoryPackageOutgrowingSpanFailsWithDiskFull) {
		auto memory = makeMemoryStorage(*this);
		const auto package = _system.requestPackage(RequestPackageStorageOptions { .storage = clone(memory).into<MemoryStorage>() });
		ASSERT_TRUE(package.has_value());

		// Note: The memory span holds 9216 bytes; the archive does not fit.
		auto data = BufferArchive {};
		const auto payload = std::string(4096uz, 'x');
		data.reserve(payload.size());
		data.serializeBytes(const_cast<char*>(payload.data()), payload.size(), ArchiveStreamMode::eStore);
		data.setType(ArchiveType::eRaw);

		const auto result = _system.mutate(
			clone(package.value()),
			[&](_Inout_ ref<ReadWritePackage> rwp_) -> bool {
				auto& linked = rwp_.getLinker().add({ .type = ArchiveType::eUndefined, .guid = ArchiveGuid::random() });
				linked.changes.emplace_back(::hg::engine::resource::package::ArchiveDeltaAdd { .where = streamoff {}, .sizedData = data });
				return true;
			}
		);
		ASSERT_FALSE(result.has_value());
		ASSERT_TRUE(result.error().is<::hg::engine::io::CommitError>());
		const auto& error = result.error().as<::hg::engine::io::CommitError>();
		EXPECT_EQ(error.kind, ::hg::engine::io::CommitError::Kind::eDiskFull);
		EXPECT_FALSE(error.path.empty());
	}

	TEST_F(MutationIntegrationFixture, RequestPackageRejectsCorruptBlob) {
		auto memory = makeMemoryStorage(*this);
		const auto written = _system.mutate(
			clone(memory),
			[](_In_ ref<Blob> blob_) {
				Array<_::byte, 256> garbage {};
				garbage.fill(_::byte { 0xAB });
				blob_.write(streamoff {}, std::span<_::byte> { garbage });
				return blob_.size();
			}
		);
		ASSERT_TRUE(written.has_value());
		ASSERT_GT(written.value(), 0LL);

		const auto package = _system.requestPackage(RequestPackageStorageOptions { .storage = clone(memory).into<MemoryStorage>() });
		ASSERT_FALSE(package.has_value());
		ASSERT_TRUE(package.error().is<std::invalid_argument>());
		EXPECT_NE(String { package.error().as<std::invalid_argument>().what() }.find("package structure is invalid"), String::npos);

		// Nothing half-built: no package storage refers to the rejected backing.
		auto referrers = Vector<Arci<IStorage>> {};
		_registry.findReferrerStorages(clone(PackageScheme), memory, referrers);
		EXPECT_TRUE(referrers.empty());

		// A package storage forced onto the corrupt backing refuses both access paths.
		auto packGuid = Guid {};
		GuidGenerate(packGuid);
		auto packStore = _registry.insert(PackageStorageDescriptor { PackageUrl { clone(packGuid) }, clone(memory) });
		ASSERT_NE(packStore, nullptr);

		bool reached = false;
		const auto queried = _system.query(
			clone(packStore).into<PackageStorage>(),
			[&reached](_In_ ref<const ReadonlyPackage>) {
				reached = true;
			}
		);
		EXPECT_FALSE(queried.has_value());

		const auto mutated = _system.mutate(
			clone(packStore).into<PackageStorage>(),
			[&reached](_Inout_ ref<ReadWritePackage>) -> bool {
				reached = true;
				return true;
			}
		);
		EXPECT_FALSE(mutated.has_value());
		EXPECT_FALSE(reached);

		// The rejected backing keeps its bytes.
		const auto first = _system.query(
			clone(memory),
			[](_In_ ref<const Blob> blob_) {
				auto byte = _::byte {};
				std::ignore = blob_.read(streamoff {}, std::span<_::byte> { &byte, 1uLL });
				return byte;
			}
		);
		ASSERT_TRUE(first.has_value());
		EXPECT_EQ(first.value(), _::byte { 0xAB });
	}
}
