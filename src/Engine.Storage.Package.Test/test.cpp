#include "pch.h"

/**/

#include <cstring>

import Engine.Common;
import Engine.Config;
import Engine.Resource.Archive;
import Engine.Resource.Blob;
import Engine.Resource.Package;
import Engine.Storage.Package;
import Engine.Storage.Registry;

using namespace hg::engine::storage::package;
using namespace hg::engine::resource;
using namespace hg;

namespace PackageModule {
	TEST(Package, BaseLifecycle) {

		auto blob = ByteSpanBlob {};
		auto readonlyPackage = engine::storage::package::make_readonly_package(blob);
		auto readWritePackage = engine::storage::package::make_read_write_package(blob);

		constexpr auto nullGuid = Array<_::byte, 16> {};
		EXPECT_NE(readonlyPackage.getHeader().guid, nullGuid);
		EXPECT_NE(readWritePackage.getHeader().guid, nullGuid);
	}

	TEST(Package, StoreEmptyPackageToMemory) {

		// Attention: TBD: Check for system endianness
		auto raw = Array<_::byte, sizeof(PackageHeader) + sizeof(PackageFooter)> {};
		auto memory = std::span<_::byte> { raw };

		/**/

		const PackageVersion version { 27859368927uLL };
		const PackageGuid guid { 278608376uL, 11632uL, 7635uL, 36758197986519uLL };

		/**/

		{
			auto blob = ByteSpanBlob { memory };
			auto package = engine::storage::package::make_read_write_package(blob);

			ref<PackageHeader> header = package.getHeader();
			ref<PackageFooter> footer = package.getFooter();

			header.endianness = PackageEndianness::eLittleEndian;

			header.version = version;
			guid.hostToNetwork(header.guid);

			header.compression = PackageCompression::eNone;
			header.packageSize = 0uLL;
			header.inflatedSize = 0uLL;
			header.indexOffset = sizeof(PackageHeader);
			header.indexSize = 0uLL;
			header.metaOffset = sizeof(PackageHeader);
			header.metaSize = 0uLL;
			header.compDataOffset = 0uLL;
			header.compDataSize = 0uLL;

			// Write Package data
			EXPECT_TRUE(engine::storage::package::writeLinker(header, package.getLinker(), blob));
			EXPECT_TRUE(engine::storage::package::writeHeader(header, blob));
			EXPECT_TRUE(engine::storage::package::writeFooter(header, footer, blob));
		}

		/**/

		{
			ASSERT_GE(memory.size_bytes(), sizeof(PackageHeader));
			const auto* const storedHeader = reinterpret_cast<const ptr<const PackageHeader>>(memory.data());

			// Check Magic Bytes
			{
				for (auto i = 0; i < PackageMagicBytes.size(); ++i) {
					EXPECT_EQ(storedHeader->magicBytes[i], PackageMagicBytes[i]);
				}

				EXPECT_EQ(storedHeader->magicVersion, PackageMagicVersion[0]);
				EXPECT_EQ(storedHeader->endianness, PackageEndianness::eLittleEndian);
			}

			// Check Package Version
			{
				if (std::endian::native != std::endian::little) {
					auto tmp = std::byteswap(version);
					EXPECT_EQ(storedHeader->version, tmp);
				} else {
					EXPECT_EQ(storedHeader->version, version);
				}
			}

			// Check Package Guid
			{
				auto storedGuid = PackageGuid::networkToHost(storedHeader->guid);
				EXPECT_EQ(storedGuid, guid);
			}

			// Check Package Compression
			{
				EXPECT_EQ(storedHeader->compression, PackageCompression::eNone);
			}

			// Check Package/Inflate Size
			{
				EXPECT_EQ(storedHeader->packageSize, 0);
				EXPECT_EQ(storedHeader->inflatedSize, 0);
			}

			// Check Index, Meta and Compression Segment
			{
				if (std::endian::native != std::endian::little) {

					constexpr auto pkgHeadSize = std::byteswap(sizeof(PackageHeader));
					EXPECT_EQ(storedHeader->indexOffset, pkgHeadSize);
					EXPECT_EQ(storedHeader->indexSize, 0);

					EXPECT_EQ(storedHeader->metaOffset, pkgHeadSize);
					EXPECT_EQ(storedHeader->metaSize, 0);

					EXPECT_EQ(storedHeader->compDataOffset, 0);
					EXPECT_EQ(storedHeader->compDataSize, 0);

				} else {

					EXPECT_EQ(storedHeader->indexOffset, sizeof(PackageHeader));
					EXPECT_EQ(storedHeader->indexSize, 0);

					EXPECT_EQ(storedHeader->metaOffset, sizeof(PackageHeader));
					EXPECT_EQ(storedHeader->metaSize, 0);

					EXPECT_EQ(storedHeader->compDataOffset, 0);
					EXPECT_EQ(storedHeader->compDataSize, 0);
				}
			}
		}
	}

	TEST(Package, LoadEmptyPackageFromMemory) {
		// Attention: TBD: Check for system endianess

		auto raw = Array<_::byte, sizeof(PackageHeader) + sizeof(PackageFooter)> {};
		auto memory = std::span<_::byte> { raw.data(), raw.size() };

		/**/

		PackageVersion version { 1uLL };
		PackageGuid guid { 278608376uL, 11632uL, 7635uL, 36758197986519uLL };

		/**/

		{
			Array<_::byte, 16> htonPackageGuid {};
			guid.hostToNetwork(htonPackageGuid);

			PackageHeader header {
				.magicBytes = PackageMagicBytes,
				.magicVersion = PackageMagicVersion[0],
				.endianness = PackageEndianness::eBigEndian,
				.version = version,
				.guid = htonPackageGuid,
				.compression = PackageCompression::eNone,
				.indexOffset = sizeof(PackageHeader),
				.metaOffset = sizeof(PackageHeader)
			};

			PackageFooter footer {
				.crc32 = {},
				.magicBytes = PackageMagicBytes,
				.magicVersion = PackageMagicVersion[0],
				.endianess = PackageEndianness::eBigEndian
			};

			/**/

			ASSERT_GE(memory.size(), sizeof(header) + sizeof(footer));

			std::memcpy(memory.data(), &header, sizeof(header));
			std::memcpy(memory.data() + sizeof(header), &footer, sizeof(footer));

			// Seal: footer crc covers everything before the footer (stored big-endian in the 8-byte field).
			ByteSpanBlob sealBlob { memory, memory.size() };
			const u64 crc = std::byteswap(engine::storage::package::computeChecksum(sealBlob, sizeof(header)).value());
			std::memcpy(memory.data() + sizeof(header), &crc, sizeof(crc));
		}

		/**/

		{
			auto blob = ByteSpanBlob { memory, memory.size() };
			auto opened = engine::storage::package::reconstruct_readonly_package(blob);
			ASSERT_TRUE(opened.has_value()) << "kind=" << static_cast<int>(opened.error().kind) << " off=" << opened.error().offset << " len=" << opened.error().length;
			auto package = ::hg::move(opened).value();
			const auto& header = package.getHeader();

			// Check Magic Bytes
			{
				for (decltype(PackageMagicBytes)::size_type i = 0; i < PackageMagicBytes.size(); ++i) {
					EXPECT_EQ(_::byte { header.magicBytes[i] }, PackageMagicBytes[i]);
				}

				EXPECT_EQ(header.magicVersion, PackageMagicVersion[0]);
				EXPECT_EQ(header.endianness, PackageEndianness::eBigEndian);
			}

			// Check Package Version
			{
				if (std::endian::native != std::endian::little) {
					auto tmp = std::byteswap(version);
					EXPECT_EQ(header.version, tmp);
				} else {
					EXPECT_EQ(header.version, version);
				}
			}

			// Check Package Guid
			{
				auto cmpGuid = PackageGuid::networkToHost(header.guid);
				EXPECT_EQ(cmpGuid, guid);
			}

			// Check Package Compression
			{
				EXPECT_EQ(header.compression, PackageCompression::eNone);
			}

			// Check Package/Inflate Size
			{
				EXPECT_EQ(header.packageSize, 0);
				EXPECT_EQ(header.inflatedSize, 0);
			}

			// Check Index, Meta and Compression Segment
			{
				if (std::endian::native != std::endian::little) {

					constexpr auto pkgHeadSize = std::byteswap(sizeof(PackageHeader));
					EXPECT_EQ(header.indexOffset, pkgHeadSize);
					EXPECT_EQ(header.indexSize, 0);

					EXPECT_EQ(header.metaOffset, pkgHeadSize);
					EXPECT_EQ(header.metaSize, 0);

					EXPECT_EQ(header.compDataOffset, 0);
					EXPECT_EQ(header.compDataSize, 0);

				} else {

					EXPECT_EQ(header.indexOffset, sizeof(PackageHeader));
					EXPECT_EQ(header.indexSize, 0);

					EXPECT_EQ(header.metaOffset, sizeof(PackageHeader));
					EXPECT_EQ(header.metaSize, 0);

					EXPECT_EQ(header.compDataOffset, 0);
					EXPECT_EQ(header.compDataSize, 0);
				}
			}
		}
	}

	/**/

	TEST(PackageLinker, ArchiveDeltaAdd) {

		constexpr auto data = R"(Hello World)"sv;

		auto raw = Array<
			_::byte,
			sizeof(PackageHeader) + sizeof(PackageFooter) + 8448uLL +
			sizeof(package::Indexed) * 1uLL + data.size()
		> {};
		auto blob = ByteSpanBlob { raw };

		auto package = make_read_write_package(blob);

		/**/

		auto initialResult = commit_package_changes(package);
		EXPECT_TRUE(initialResult.has_value());

		/**/

		auto guid = ArchiveGuid::random();
		auto archive = make_uptr<BufferArchive>();
		archive->reserve(data.size());
		archive->setType(ArchiveType::eRaw);

		for (const auto& ch : data) { *archive << ch; }

		/**/

		const auto prevSize = package.getHeader().packageSize;

		auto& linked = package.getLinker().add({ .type = ArchiveType::eUndefined, .guid = guid });
		linked.changes.emplace_back(package::ArchiveDeltaAdd { .where = streamoff {}, .sizedData = *archive });

		/**/

		auto updateResult = commit_package_changes(package);
		ASSERT_TRUE(updateResult.has_value());

		const auto expectedSize = prevSize + archive->size() + sizeof(package::Indexed);
		EXPECT_GE(package.getHeader().packageSize, expectedSize);

		EXPECT_EQ(package.getLinker().count(), 1uLL);
		EXPECT_NE(package.getLinker()[0], None);
		EXPECT_NE(package.getLinker()[guid], None);

		/**/

		std::span reintSpan = std::span { raw }.subspan(packageContentBaseV2, data.size());
		auto reintArchive = MemoryReadonlyArchive { reintSpan };

		auto recover = string {};
		recover.resize(data.size(), '\0');

		for (auto& ch : recover) {
			reintArchive >> ch;
		}

		EXPECT_EQ(recover, data);
	}

	TEST(PackageLinker, ArchiveDeltaReplace) {

		constexpr auto data0 = R"(This payload should stay at the top.)"sv;
		constexpr auto data1 = R"(This payload should be replaced.)"sv;
		constexpr auto data2 = R"(This payload should stay at the end.)"sv;

		constexpr auto update1 = R"(This payload should replace the previous one)"sv;

		auto raw = Array<
			_::byte,
			sizeof(PackageHeader) + sizeof(PackageFooter) + 8448uLL +
			sizeof(package::Indexed) * 3uLL +
			data0.size() + (std::max)(data1.size(), update1.size()) + data2.size()
		> {};
		auto blob = ByteSpanBlob { raw };

		auto package = make_read_write_package(blob);

		/**/

		auto guid0 = ArchiveGuid::random();
		auto guid1 = ArchiveGuid::random();
		auto guid2 = ArchiveGuid::random();

		auto ar0 = make_uptr<BufferArchive>();
		auto ar1 = make_uptr<BufferArchive>();
		auto ar2 = make_uptr<BufferArchive>();

		ar0->reserve(data0.size());
		ar0->setType(ArchiveType::eRaw);
		ar1->reserve(data1.size());
		ar1->setType(ArchiveType::eRaw);
		ar2->reserve(data2.size());
		ar2->setType(ArchiveType::eRaw);

		for (const auto& ch : data0) { *ar0 << ch; }
		for (const auto& ch : data1) { *ar1 << ch; }
		for (const auto& ch : data2) { *ar2 << ch; }

		auto& linker = package.getLinker();

		auto& lk0 = linker.add({ .type = ArchiveType::eUndefined, .guid = guid0 });
		auto& lk1 = linker.add({ .type = ArchiveType::eUndefined, .guid = guid1 });
		auto& lk2 = linker.add({ .type = ArchiveType::eUndefined, .guid = guid2 });

		lk0.changes.emplace_back(package::ArchiveDeltaAdd { .where = 0uLL, .sizedData = *ar0 });
		lk1.changes.emplace_back(package::ArchiveDeltaAdd { .where = 0uLL, .sizedData = *ar1 });
		lk2.changes.emplace_back(package::ArchiveDeltaAdd { .where = 0uLL, .sizedData = *ar2 });

		ASSERT_TRUE(commit_package_changes(package).has_value());

		/**/

		const auto prevSize = package.getHeader().packageSize;

		auto target = package.getLinker()[guid1];
		ASSERT_NE(target, None);

		auto archive = make_uptr<BufferArchive>();
		archive->reserve(update1.size());
		for (const auto& ch : update1) { *archive << ch; }

		target->changes.emplace_back(
			package::ArchiveDeltaReplace {
				.where = streamoff {},
				.byteCount = target->data.size,
				.withSizedData = *archive,
			}
		);
		EXPECT_EQ(target->changes.size(), 1uLL);

		auto updateResult = commit_package_changes(package);
		ASSERT_TRUE(updateResult.has_value());

		// Warning: We just require/assume that update1.size is bigger than data1.size ( unsigned type )
		constexpr auto sizeDiff = update1.size() - data1.size();
		const auto expectedSize = prevSize + sizeDiff;
		EXPECT_LE(package.getHeader().packageSize, expectedSize);

		/**/

		EXPECT_EQ(package.getLinker().count(), 3uLL);
		EXPECT_NE(package.getLinker()[guid1], None);
		EXPECT_EQ(package.getLinker()[guid0]->data.size, ar0->size());
		EXPECT_EQ(package.getLinker()[guid1]->data.size, archive->size());
		EXPECT_EQ(package.getLinker()[guid2]->data.size, ar2->size());

		/**/

		auto recoverSize = data0.size();
		std::span reintSpan = std::span { raw }.subspan(packageContentBaseV2 + package.getLinker()[guid0]->data.offset, recoverSize);
		auto reintArchive0 = MemoryReadonlyArchive { reintSpan };

		auto recover = string {};
		recover.resize(recoverSize, '\0');

		for (auto& ch : recover) {
			reintArchive0 >> ch;
		}

		EXPECT_EQ(recover, data0);

		/**/

		recoverSize = update1.size();
		reintSpan = std::span { raw }.subspan(packageContentBaseV2 + package.getLinker()[guid1]->data.offset, recoverSize);
		auto reintArchive1 = MemoryReadonlyArchive { reintSpan };

		recover.clear();
		recover.resize(recoverSize, '\0');

		for (auto& ch : recover) {
			reintArchive1 >> ch;
		}

		EXPECT_EQ(recover, update1);

		/**/

		recoverSize = data2.size();
		reintSpan = std::span { raw }.subspan(packageContentBaseV2 + package.getLinker()[guid2]->data.offset, recoverSize);
		auto reintArchive2 = MemoryReadonlyArchive { reintSpan };

		recover.clear();
		recover.resize(recoverSize, '\0');

		for (auto& ch : recover) {
			reintArchive2 >> ch;
		}

		EXPECT_EQ(recover, data2);
	}

	TEST(PackageLinker, ArchiveDeltaDrop) {

		constexpr auto data0 = R"(This payload should stay at the top.)"sv;
		constexpr auto data1 = R"(This payload should be removed.)"sv;
		constexpr auto data2 = R"(This payload should stay at the end.)"sv;

		auto raw = Array<
			_::byte,
			sizeof(PackageHeader) + sizeof(PackageFooter) + 8448uLL +
			sizeof(package::Indexed) * 3uLL +
			data0.size() + data1.size() + data2.size()
		> {};
		auto blob = ByteSpanBlob { raw };

		auto package = make_read_write_package(blob);

		/**/

		auto guid0 = ArchiveGuid::random();
		auto guid1 = ArchiveGuid::random();
		auto guid2 = ArchiveGuid::random();

		auto ar0 = make_uptr<BufferArchive>();
		auto ar1 = make_uptr<BufferArchive>();
		auto ar2 = make_uptr<BufferArchive>();

		ar0->reserve(data0.size());
		ar0->setType(ArchiveType::eRaw);
		ar1->reserve(data1.size());
		ar1->setType(ArchiveType::eRaw);
		ar2->reserve(data2.size());
		ar2->setType(ArchiveType::eRaw);

		for (const auto& ch : data0) { *ar0 << ch; }
		for (const auto& ch : data1) { *ar1 << ch; }
		for (const auto& ch : data2) { *ar2 << ch; }

		auto& linker = package.getLinker();

		auto& lk0 = linker.add({ .type = ArchiveType::eUndefined, .guid = guid0 });
		auto& lk1 = linker.add({ .type = ArchiveType::eUndefined, .guid = guid1 });
		auto& lk2 = linker.add({ .type = ArchiveType::eUndefined, .guid = guid2 });

		lk0.changes.emplace_back(package::ArchiveDeltaAdd { .where = 0uLL, .sizedData = *ar0 });
		lk1.changes.emplace_back(package::ArchiveDeltaAdd { .where = 0uLL, .sizedData = *ar1 });
		lk2.changes.emplace_back(package::ArchiveDeltaAdd { .where = 0uLL, .sizedData = *ar2 });

		ASSERT_TRUE(commit_package_changes(package).has_value());

		/**/

		const auto prevSize = package.getHeader().packageSize;

		auto target = package.getLinker()[guid1];
		ASSERT_NE(target, None);

		target->changes.emplace_back(package::ArchiveDeltaDrop { streamoff {}, static_cast<streamsize>(ar1->size()) });
		EXPECT_EQ(target->changes.size(), 1uLL);

		auto updateResult = commit_package_changes(package);
		ASSERT_TRUE(updateResult.has_value());

		const auto expectedSize = (prevSize - ar1->size()) - sizeof(package::IndexedV2);
		EXPECT_EQ(package.getHeader().packageSize, expectedSize);

		/**/

		EXPECT_EQ(package.getLinker().count(), 2uLL);
		EXPECT_EQ(package.getLinker()[guid0]->data.size, ar0->size());
		EXPECT_EQ(package.getLinker()[guid1], None);
		EXPECT_EQ(package.getLinker()[guid2]->data.size, ar2->size());

		const auto expectedBlobSize = packageContentBaseV2 + expectedSize;
		EXPECT_EQ(blob.size(), expectedBlobSize);
	}

	TEST(PackageLinker, MultiArchiveDeltaReplace) {

		constexpr auto data0 = R"(This payload should stay at the top.)"sv;
		constexpr auto data1 = R"(This payload should be replaced.)"sv;
		constexpr auto data2 = R"(This payload should stay at the end.)"sv;

		constexpr auto update1 = R"(replace the previous one.)"sv;
		constexpr auto update2 = R"(merged data)"sv;

		auto raw = Array<
			_::byte,
			sizeof(PackageHeader) + sizeof(PackageFooter) + 8448uLL +
			sizeof(package::Indexed) * 3uLL +
			data0.size() + (data1.size() + update1.size() + update2.size()) + data2.size()
		> {};
		auto blob = ByteSpanBlob { raw };

		auto package = make_read_write_package(blob);

		/**/

		auto guid0 = ArchiveGuid::random();
		auto guid1 = ArchiveGuid::random();
		auto guid2 = ArchiveGuid::random();

		auto ar0 = make_uptr<BufferArchive>();
		auto ar1 = make_uptr<BufferArchive>();
		auto ar2 = make_uptr<BufferArchive>();

		ar0->reserve(data0.size());
		ar0->setType(ArchiveType::eRaw);
		ar1->reserve(data1.size());
		ar1->setType(ArchiveType::eRaw);
		ar2->reserve(data2.size());
		ar2->setType(ArchiveType::eRaw);

		for (const auto& ch : data0) { *ar0 << ch; }
		for (const auto& ch : data1) { *ar1 << ch; }
		for (const auto& ch : data2) { *ar2 << ch; }

		auto& linker = package.getLinker();

		auto& lk0 = linker.add({ .type = ArchiveType::eUndefined, .guid = guid0 });
		auto& lk1 = linker.add({ .type = ArchiveType::eUndefined, .guid = guid1 });
		auto& lk2 = linker.add({ .type = ArchiveType::eUndefined, .guid = guid2 });

		lk0.changes.emplace_back(package::ArchiveDeltaAdd { .where = 0uLL, .sizedData = *ar0 });
		lk1.changes.emplace_back(package::ArchiveDeltaAdd { .where = 0uLL, .sizedData = *ar1 });
		lk2.changes.emplace_back(package::ArchiveDeltaAdd { .where = 0uLL, .sizedData = *ar2 });

		ASSERT_TRUE(commit_package_changes(package).has_value());

		/**/

		const auto prevSize = package.getHeader().packageSize;

		auto target = package.getLinker()[guid1];
		ASSERT_NE(target, None);

		auto archive1 = make_uptr<BufferArchive>();
		archive1->reserve(update1.size());
		for (const auto& ch : update1) { *archive1 << ch; }

		auto archive2 = make_uptr<BufferArchive>();
		archive2->reserve(update2.size());
		for (const auto& ch : update2) { *archive2 << ch; }

		target->changes.emplace_back(
			package::ArchiveDeltaReplace {
				.where = streamoff { 20 },
				.byteCount = data1.size() - 20,
				.withSizedData = *archive1,
			}
		);
		target->changes.emplace_back(
			package::ArchiveDeltaReplace {
				.where = streamoff { 5 },
				.byteCount = 7,
				.withSizedData = *archive2,
			}
		);
		EXPECT_EQ(target->changes.size(), 2uLL);

		auto updateResult = commit_package_changes(package);
		ASSERT_TRUE(updateResult.has_value());

		// Warning: We just require/assume that update1.size is bigger than data1.size ( unsigned type )s
		// 224 for 32-byte v1 index entries, plus 16 bytes per entry for 48-byte v2 entries.
		constexpr auto expectedSize = 272;
		EXPECT_LE(package.getHeader().packageSize, expectedSize);

		/**/

		constexpr auto merged1 = "This merged data should replace the previous one."sv;

		EXPECT_EQ(package.getLinker().count(), 3uLL);
		EXPECT_NE(package.getLinker()[guid1], None);
		EXPECT_EQ(package.getLinker()[guid0]->data.size, ar0->size());
		EXPECT_EQ(package.getLinker()[guid1]->data.size, merged1.size());
		EXPECT_EQ(package.getLinker()[guid2]->data.size, ar2->size());

		/**/

		auto recoverSize = data0.size();
		std::span reintSpan = std::span { raw }.subspan(packageContentBaseV2 + package.getLinker()[guid0]->data.offset, recoverSize);
		auto reintArchive0 = MemoryReadonlyArchive { reintSpan };

		auto recover = string {};
		recover.resize(recoverSize, '\0');

		for (auto& ch : recover) {
			reintArchive0 >> ch;
		}

		EXPECT_EQ(recover, data0);

		/**/

		recoverSize = merged1.size();
		reintSpan = std::span { raw }.subspan(packageContentBaseV2 + package.getLinker()[guid1]->data.offset, recoverSize);
		auto reintArchive1 = MemoryReadonlyArchive { reintSpan };

		recover.clear();
		recover.resize(recoverSize, '\0');

		for (auto& ch : recover) {
			reintArchive1 >> ch;
		}

		EXPECT_EQ(recover, merged1);

		/**/

		recoverSize = data2.size();
		reintSpan = std::span { raw }.subspan(packageContentBaseV2 + package.getLinker()[guid2]->data.offset, recoverSize);
		auto reintArchive2 = MemoryReadonlyArchive { reintSpan };

		recover.clear();
		recover.resize(recoverSize, '\0');

		for (auto& ch : recover) {
			reintArchive2 >> ch;
		}

		EXPECT_EQ(recover, data2);
	}
}

namespace PackageModule {
	TEST(PackageReadWriteArchive, PreloadOutOfRangeFails) {

		auto raw = Array<_::byte, sizeof(PackageHeader) + sizeof(PackageFooter) + 8448uLL + 16uLL> {};
		auto blob = ByteSpanBlob { raw };
		auto package = make_read_write_package(blob);
		auto& linked = package.getLinker().add({ .type = ArchiveType::eRaw, .guid = ArchiveGuid::random() });

		// The linked size comes from the package index; here it claims more than the storage holds.
		linked.data = LinkedDataSpan { .offset = 0LL, .size = 1024LL };
		{
			auto archive = PackageReadWriteArchive { package, linked };
			archive.preload(linked.data.size);
			EXPECT_TRUE(archive.hasError());
		}

		// A preload larger than the linked span must not read past it.
		linked.data = LinkedDataSpan { .offset = 0LL, .size = 8LL };
		{
			auto archive = PackageReadWriteArchive { package, linked };
			archive.preload(16LL);
			EXPECT_TRUE(archive.hasError());
		}
	}
}

namespace PackageModule {
	namespace {
		/* Serves reads of up to `limit` bytes only, as a failing or truncated storage would. */
		class ShortReadBlob final :
			public InheritMeta<ShortReadBlob, Blob> {
		public:
			explicit ShortReadBlob(std::span<_::byte> bytes_, const size_t limit_) :
				inner(bytes_),
				limit(limit_) {}

			ByteSpanBlob inner;
			size_t limit;

			std::span<_::byte> read(streamoff offset_, mref<std::span<_::byte>> dst_) const override {
				return inner.read(offset_, dst_.first((std::min)(dst_.size(), limit)));
			}

			std::span<_::byte> write(streamoff offset_, mref<std::span<_::byte>> src_) override {
				return inner.write(offset_, ::hg::move(src_));
			}

			bool trim(size_t tailSize_) override { return inner.trim(tailSize_); }
			[[nodiscard]] Result<Rc<Blob>, engine::io::CommitError> beginReplace(const streamsize size_) override {
				return inner.beginReplace(size_);
			}

			[[nodiscard]] Result<void, engine::io::CommitError> finishReplace(mref<Rc<Blob>> replacement_) override {
				return inner.finishReplace(::hg::move(replacement_));
			}

			[[nodiscard]] streamsize size() const noexcept override { return inner.size(); }
		};
	}

	TEST(PackageLinker, CommitFailsOnShortChecksumRead) {

		constexpr auto dataSize = 512uLL;
		auto raw = Array<_::byte, sizeof(PackageHeader) + sizeof(PackageFooter) + 8448uLL + 2uLL * sizeof(package::IndexedV2) + 2uLL * dataSize + 1024uLL> {};
		ShortReadBlob blob { raw, raw.size() };

		auto package = make_read_write_package(blob);
		ASSERT_TRUE(commit_package_changes(package).has_value());

		auto archive = make_uptr<BufferArchive>();
		archive->reserve(dataSize);
		archive->setType(ArchiveType::eRaw);
		for (size_t i = 0; i < dataSize; ++i) { *archive << static_cast<u8>(i); }

		auto& first = package.getLinker().add({ .type = ArchiveType::eUndefined, .guid = ArchiveGuid::random() });
		first.changes.emplace_back(package::ArchiveDeltaAdd { .where = streamoff {}, .sizedData = *archive });
		auto& second = package.getLinker().add({ .type = ArchiveType::eUndefined, .guid = ArchiveGuid::random() });
		second.changes.emplace_back(package::ArchiveDeltaAdd { .where = streamoff {}, .sizedData = *archive });

		ASSERT_TRUE(commit_package_changes(package).has_value());

		// The next commit copies the untouched archive while streaming; a short read must not yield a verified copy of stale bytes.
		auto replacement = make_uptr<BufferArchive>();
		replacement->reserve(8uLL);
		replacement->setType(ArchiveType::eRaw);
		for (size_t i = 0; i < 8uLL; ++i) {
			*replacement << static_cast<u8>(i);
		}

		blob.limit = 256uLL;
		second.changes.emplace_back(package::ArchiveDeltaReplace { .where = 0, .byteCount = 8, .withSizedData = *replacement });
		EXPECT_FALSE(commit_package_changes(package).has_value());
	}

	TEST(Package, NonAsciiPackageFileUrlIsRecognized) {
		const auto path = fs::Path::fromUtf8(u8"\u65E5\u672C.imp");
		ASSERT_TRUE(path.has_value());
		EXPECT_EQ(path->toUtf8().value(), u8"\u65E5\u672C.imp");
		EXPECT_TRUE(isPackageFileUrl(engine::storage::FileUrl { "file"sv, fs::Path { *path } }));

		// A non-ANSI extension is no package extension; the old string() conversion threw here.
		const auto foreign = fs::Path::fromUtf8(u8"pkg.\u65E5\u672C");
		ASSERT_TRUE(foreign.has_value());
		EXPECT_FALSE(isPackageFileUrl(engine::storage::FileUrl { "file"sv, fs::Path { *foreign } }));
		EXPECT_EQ(foreign->toUtf8().value(), u8"pkg.\u65E5\u672C");
	}
}
