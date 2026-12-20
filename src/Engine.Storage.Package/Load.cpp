#include <stddef.h>

/**/

#include "Load.hpp"

import Engine.Crypto;
import Engine.Resource.Archive;
import Engine.Resource.Package;
import std;

using namespace hg::engine::storage::package;
using namespace hg::engine::resource::package;
using namespace hg::engine::resource;
using namespace hg;

namespace {
	using Kind = PackageError::Kind;

	constexpr u64 headerSize = sizeof(PackageHeader);
	constexpr u64 footerSize = sizeof(PackageFooter);

	[[nodiscard]] PackageError malformed(const u64 offset_, const u64 length_) noexcept;

	[[nodiscard]] bool validEndianness(const PackageEndianness value_) noexcept;

	/**
	 * Empty (0, 0) or a range inside `[headerSize, limit_]` without overflow
	 */
	[[nodiscard]] bool validRange(const u64 offset_, const u64 size_, const u64 limit_, const u64 base_ = headerSize) noexcept;

	[[nodiscard]] bool validSlot(ref<const PackageSlot> slot_) noexcept;

	[[nodiscard]] bool readSlot(ref<const Blob> blob_, const u8 index_, ref<PackageSlot> out_) noexcept;

	[[nodiscard]] Opt<PackageError> validateHeaderV2(ref<const Blob> blob_, ref<const PackageHeader> header_) noexcept;

	template <typename LinkerType, typename LinkedType, typename IndexType, typename BlobType>
	[[nodiscard]] Result<LinkerType, PackageError> linkIndex(
		ref<BlobType> blob_,
		ref<const PackageHeader> header_,
		const u32 indexCrc_ = 0uL
	) noexcept;

	template <typename LinkerType, typename LinkedType, typename BlobType>
	[[nodiscard]] Result<LinkerType, PackageError> linkV2(ref<BlobType> blob_, ref<const ActiveSlot> active_) noexcept;
}

/**/

Result<PackageHeader, PackageError> engine::storage::package::readHeader(ref<const Blob> blob_) noexcept {

	const auto available = blob_.size();
	// Note: An indeterminate size (`< 0`, e.g. memory blobs) is bounded by probing the last byte below.
	if (available >= 0 && static_cast<u64>(available) < headerSize + footerSize) {
		return Result<PackageHeader, PackageError>::unexpected(malformed(0uLL, headerSize + footerSize));
	}

	/**/

	auto archive = BufferArchive {};
	archive.resize(sizeof(PackageHeader));
	archive.seek(0);

	const auto read = blob_.read(streamoff {}, archive.getByteSpan());
	if (read.size() < headerSize) {
		return Result<PackageHeader, PackageError>::unexpected(malformed(0uLL, headerSize));
	}

	/**/

	auto header = PackageHeader {};

	archive.serializeBytes(header.magicBytes.data(), header.magicBytes.size(), ArchiveStreamMode::eLoad);
	archive >> header.magicVersion;
	archive >> header.endianness;

	archive >> header.version;
	archive.serializeBytes(header.guid.data(), header.guid.size(), ArchiveStreamMode::eLoad);
	archive >> header.compression;

	archive >> header.__reserved__;

	archive >> header.packageSize;
	archive >> header.inflatedSize;

	archive >> header.indexOffset;
	archive >> header.indexSize;
	archive >> header.metaOffset;
	archive >> header.metaSize;
	archive >> header.compDataOffset;
	archive >> header.compDataSize;

	/**/

	if (header.magicBytes != PackageMagicBytes || header.magicVersion != PackageMagicVersion[0]) {
		return Result<PackageHeader, PackageError>::unexpected(malformed(0uLL, 7uLL));
	}

	if (not validEndianness(header.endianness)) {
		return Result<PackageHeader, PackageError>::unexpected(malformed(offsetof(PackageHeader, endianness), 1uLL));
	}

	if (header.version > 1uLL) {
		return Result<PackageHeader, PackageError>::unexpected(
			PackageError { Kind::eNewer, offsetof(PackageHeader, version), sizeof(PackageVersion) }
		);
	}

	/**/

	if (available >= 0) {
		const auto total = static_cast<u64>(available);
		if (header.packageSize > total - headerSize - footerSize) {
			return Result<PackageHeader, PackageError>::unexpected(malformed(offsetof(PackageHeader, packageSize), 8uLL));
		}

	} else {
		const auto last = static_cast<u64>((std::numeric_limits<streamoff>::max)()) - headerSize - footerSize;
		auto probe = _::byte {};
		if (header.packageSize > last ||
			blob_.read(
				static_cast<streamoff>(headerSize + header.packageSize + footerSize - 1uLL),
				std::span<_::byte> { &probe, 1uLL }
			).size() != 1uLL) {
			return Result<PackageHeader, PackageError>::unexpected(malformed(offsetof(PackageHeader, packageSize), 8uLL));
		}
	}

	const auto limit = headerSize + header.packageSize;
	if (not validRange(header.indexOffset, header.indexSize, limit)) {
		return Result<PackageHeader, PackageError>::unexpected(malformed(offsetof(PackageHeader, indexOffset), 16uLL));
	}

	if (not validRange(header.metaOffset, header.metaSize, limit)) {
		return Result<PackageHeader, PackageError>::unexpected(malformed(offsetof(PackageHeader, metaOffset), 16uLL));
	}

	if (not validRange(header.compDataOffset, header.compDataSize, limit)) {
		return Result<PackageHeader, PackageError>::unexpected(malformed(offsetof(PackageHeader, compDataOffset), 16uLL));
	}

	/**/

	return Result<PackageHeader, PackageError>::expected(::hg::move(header));
}

Opt<PackageHeader> engine::storage::package::probeHead(ref<const Blob> blob_, const streamoff offset_) noexcept {

	auto head = Array<_::byte, 16> {};
	const auto available = blob_.size();
	if (offset_ < 0 || (available >= 0 && static_cast<u64>(offset_) + head.size() > static_cast<u64>(available))) {
		return None;
	}

	if (blob_.read(offset_, std::span<_::byte> { head.data(), head.size() }).size() != head.size()) {
		return None;
	}

	auto probe = PackageHeader {};
	std::memcpy(&probe, head.data(), head.size());
	return SomeVal<PackageHeader>(probe);
}

bool engine::storage::package::isV1Package(ref<const Blob> blob_) noexcept {

	const auto head = probeHead(blob_, 0LL);
	if (not head.has_value()) {
		return true;
	}

	const auto& header = head.value();
	return header.magicBytes == PackageMagicBytes && header.magicVersion == PackageMagicVersion[0] && header.version == 1uLL;
}

Result<ReadonlyPackageLinker, PackageError> engine::storage::package::readLinker(
	ref<const Blob> blob_,
	ref<const PackageHeader> header_
) noexcept {
	return linkIndex<ReadonlyPackageLinker, ReadonlyLinkedArchive, Indexed>(blob_, header_);
}

Result<ReadWritePackageLinker, PackageError> engine::storage::package::readLinker(
	ref<Blob> blob_,
	ref<const PackageHeader> header_
) noexcept {
	return linkIndex<ReadWritePackageLinker, ReadWriteLinkedArchive, Indexed>(blob_, header_);
}

Result<ReadonlyPackageLinker, PackageError> engine::storage::package::readLinker(
	ref<const Blob> blob_,
	ref<const ActiveSlot> active_
) noexcept {
	return linkV2<ReadonlyPackageLinker, ReadonlyLinkedArchive>(blob_, active_);
}

Result<ReadWritePackageLinker, PackageError> engine::storage::package::readLinker(
	ref<Blob> blob_,
	ref<const ActiveSlot> active_
) noexcept {
	return linkV2<ReadWritePackageLinker, ReadWriteLinkedArchive>(blob_, active_);
}

Result<PackageFooter, PackageError> engine::storage::package::readFooter(
	ref<const Blob> blob_,
	ref<const PackageHeader> header_
) noexcept {

	const auto footerOffset = static_cast<u64>(computeFooterOffset(header_));
	const auto available = blob_.size();
	if (available >= 0 && footerOffset + footerSize > static_cast<u64>(available)) {
		return Result<PackageFooter, PackageError>::unexpected(malformed(footerOffset, footerSize));
	}

	/**/

	auto archive = BufferArchive {};
	archive.resize(sizeof(PackageFooter));
	archive.seek(0);

	const auto read = blob_.read(static_cast<streamoff>(footerOffset), archive.getByteSpan());
	if (read.size() < footerSize) {
		return Result<PackageFooter, PackageError>::unexpected(malformed(footerOffset, footerSize));
	}

	/**/

	auto footer = PackageFooter {};

	archive.serializeBytes(footer.crc32.data(), footer.crc32.size(), ArchiveStreamMode::eLoad);
	archive.serializeBytes(footer.__reserved__.data(), footer.__reserved__.size(), ArchiveStreamMode::eLoad);
	archive.serializeBytes(footer.magicBytes.data(), footer.magicBytes.size(), ArchiveStreamMode::eLoad);
	archive >> footer.magicVersion;
	archive >> footer.endianess;

	/**/

	if (footer.magicBytes != PackageMagicBytes || footer.magicVersion != PackageMagicVersion[0] ||
		not validEndianness(footer.endianess)) {
		return Result<PackageFooter, PackageError>::unexpected(
			malformed(footerOffset + offsetof(PackageFooter, magicBytes), 8uLL)
		);
	}

	return Result<PackageFooter, PackageError>::expected(::hg::move(footer));
}

u32 engine::storage::package::computeSlotCrc(ref<const PackageSlot> slot_) noexcept {
	auto bytes = Array<_::byte, sizeof(PackageSlot)> {};
	std::memcpy(bytes.data(), &slot_, sizeof(PackageSlot));

	auto crc = engine::crypto::Crc32 {};
	crc.update(std::span<const _::byte> { bytes.data(), offsetof(PackageSlot, crc32) });
	return ::hg::move(crc).finalize();
}

Result<ActiveSlot, PackageError> engine::storage::package::readActiveSlot(ref<const Blob> blob_) noexcept {

	auto slots = Array<PackageSlot, 2> {};
	auto valid = Array<bool, 2> {};

	for (auto i = u8 {}; i < 2u; ++i) {
		const auto newer = PackageError { Kind::eNewer, i * packageSlotSize + offsetof(PackageHeader, version), sizeof(PackageVersion) };

		if (not readSlot(blob_, i, slots[i])) {
			// Note: A future layout may be shorter or differently sized; magic plus a newer version still decides.
			const auto probe = probeHead(blob_, static_cast<streamoff>(i * packageSlotSize));
			if (probe.has_value() && probe.value().magicBytes == PackageMagicBytes &&
				probe.value().magicVersion == PackageMagicVersion[0] && probe.value().version > currentPackageVersion) {
				return Result<ActiveSlot, PackageError>::unexpected(newer);
			}
			continue;
		}

		const auto& slot = slots[i];
		if (slot.header.magicBytes != PackageMagicBytes || slot.header.magicVersion != PackageMagicVersion[0] ||
			not validEndianness(slot.header.endianness)) {
			continue;
		}

		// Note: A newer writer owns the file, whatever the other slot says; a slot failing its crc is torn, not newer.
		if (slot.header.version > currentPackageVersion) {
			if (slot.crc32 == computeSlotCrc(slot)) {
				return Result<ActiveSlot, PackageError>::unexpected(newer);
			}
			continue;
		}

		valid[i] = validSlot(slot);
	}

	/**/

	if (valid[0] && valid[1]) {
		const auto index = slots[1].sequence > slots[0].sequence ? u8 { 1u } : u8 { 0u };
		return Result<ActiveSlot, PackageError>::expected(ActiveSlot { slots[index], index });
	}

	if (valid[0] || valid[1]) {
		const auto index = valid[0] ? u8 { 0u } : u8 { 1u };
		return Result<ActiveSlot, PackageError>::expected(ActiveSlot { slots[index], index });
	}

	return Result<ActiveSlot, PackageError>::unexpected(malformed(0uLL, sizeof(PackageSlot)));
}

Result<ActiveSlot, PackageError> engine::storage::package::readFallbackSlot(
	ref<const Blob> blob_,
	ref<const ActiveSlot> active_
) noexcept {

	const auto other = static_cast<u8>(active_.index == 0u ? 1u : 0u);
	auto slot = PackageSlot {};
	if (readSlot(blob_, other, slot) && slot.header.magicBytes == PackageMagicBytes &&
		slot.header.magicVersion == PackageMagicVersion[0] && validEndianness(slot.header.endianness) && validSlot(slot)) {
		return Result<ActiveSlot, PackageError>::expected(ActiveSlot { slot, other });
	}

	return Result<ActiveSlot, PackageError>::unexpected(malformed(other * packageSlotSize, sizeof(PackageSlot)));
}

Result<ActiveSlot, PackageError> engine::storage::package::selectActiveSlot(
	ref<const Blob> blob_,
	ref<bool> fellBack_
) noexcept {

	fellBack_ = false;

	auto active = readActiveSlot(blob_);
	if (not active.has_value()) {
		return active;
	}

	auto linker = readLinker(blob_, active.value());
	if (linker.has_value()) {
		return active;
	}

	// The newest slot's index is bad: the older generation is used when it passes its own checks.
	if (auto older = readFallbackSlot(blob_, active.value()); older.has_value()) {
		if (readLinker(blob_, older.value()).has_value()) {
			fellBack_ = true;
			return older;
		}
	}

	// Both bad: report the newest slot's index error.
	return Result<ActiveSlot, PackageError>::unexpected(linker.error());
}

/**/

Result<u32, PackageError> engine::storage::package::computeChecksum(ref<const Blob> blob_, const streamsize length_) {

	constexpr auto chunkSize = std::size_t { 4096uLL };
	auto buffer = Array<_::byte, chunkSize> {};
	auto checksum = engine::crypto::Crc32 {};

	auto it = streampos {};
	while (it < length_) {

		const auto nextChunkSize = std::min(static_cast<size_t>(length_ - it), chunkSize);
		auto nextChunk = std::span<_::byte> { buffer.data(), nextChunkSize };

		const auto read = blob_.read(it, std::span<_::byte> { nextChunk });
		if (read.size() != nextChunkSize) {
			return Result<u32, PackageError>::unexpected(malformed(static_cast<u64>(it), nextChunkSize));
		}

		checksum.update(std::span<const _::byte> { nextChunk.data(), nextChunkSize });

		it += nextChunkSize;
	}

	return Result<u32, PackageError>::expected(::hg::move(checksum).finalize());
}

u32 engine::storage::package::readChecksum(ref<const PackageFooter> footer_) noexcept {
	// Writer stores `byteswap(u32 crc)` widened to u64: little-endian hosts keep it in the first 4 bytes.
	if constexpr (std::endian::native == std::endian::little) {
		auto stored = u32 {};
		std::memcpy(&stored, footer_.crc32.data(), sizeof(stored));
		return std::byteswap(stored);

	} else {
		auto stored = u64 {};
		std::memcpy(&stored, footer_.crc32.data(), sizeof(stored));
		return static_cast<u32>(stored);
	}
}

Result<void, PackageError> engine::storage::package::verifyChecksum(
	ref<const Blob> blob_,
	ref<const PackageHeader> header_,
	ref<const PackageFooter> footer_
) {
	const auto footerOffset = computeFooterOffset(header_);
	const auto computed = computeChecksum(blob_, footerOffset);
	if (not computed.has_value()) {
		return Result<void, PackageError>::unexpected(computed.error());
	}

	if (computed.value() != readChecksum(footer_)) {
		return Result<void, PackageError>::unexpected(
			PackageError { Kind::eChecksum, static_cast<u64>(footerOffset), footerSize }
		);
	}
	return {};
}

/**/

namespace {
	PackageError malformed(const u64 offset_, const u64 length_) noexcept {
		return PackageError { Kind::eMalformed, offset_, length_ };
	}

	bool validEndianness(const PackageEndianness value_) noexcept {
		return value_ == PackageEndianness::eBigEndian || value_ == PackageEndianness::eLittleEndian;
	}

	bool validRange(const u64 offset_, const u64 size_, const u64 limit_, const u64 base_) noexcept {
		if (offset_ == 0uLL && size_ == 0uLL) {
			return true;
		}
		return offset_ >= base_ && offset_ <= limit_ && size_ <= limit_ - offset_;
	}

	bool validSlot(ref<const PackageSlot> slot_) noexcept {
		return slot_.header.version == currentPackageVersion && slot_.crc32 == computeSlotCrc(slot_);
	}

	bool readSlot(ref<const Blob> blob_, const u8 index_, ref<PackageSlot> out_) noexcept {

		const auto offset = static_cast<u64>(index_) * packageSlotSize;
		const auto available = blob_.size();
		if (available >= 0 && offset + sizeof(PackageSlot) > static_cast<u64>(available)) {
			return false;
		}

		auto bytes = Array<_::byte, sizeof(PackageSlot)> {};
		const auto read = blob_.read(static_cast<streamoff>(offset), std::span<_::byte> { bytes.data(), bytes.size() });
		if (read.size() != sizeof(PackageSlot)) {
			return false;
		}

		std::memcpy(&out_, bytes.data(), sizeof(PackageSlot));
		return true;
	}

	Opt<PackageError> validateHeaderV2(ref<const Blob> blob_, ref<const PackageHeader> header_) noexcept {

		const auto available = blob_.size();
		if (available >= 0) {
			const auto total = static_cast<u64>(available);
			if (total < packageContentBaseV2 || header_.packageSize > total - packageContentBaseV2) {
				return SomeVal<PackageError>(malformed(offsetof(PackageHeader, packageSize), 8uLL));
			}

		} else {
			const auto last = static_cast<u64>((std::numeric_limits<streamoff>::max)()) - packageContentBaseV2;
			auto probe = _::byte {};
			if (header_.packageSize > last ||
				blob_.read(
					static_cast<streamoff>(packageContentBaseV2 + header_.packageSize - 1uLL),
					std::span<_::byte> { &probe, 1uLL }
				).size() != 1uLL) {
				return SomeVal<PackageError>(malformed(offsetof(PackageHeader, packageSize), 8uLL));
			}
		}

		const auto limit = packageContentBaseV2 + header_.packageSize;
		if (not validRange(header_.indexOffset, header_.indexSize, limit, packageContentBaseV2)) {
			return SomeVal<PackageError>(malformed(offsetof(PackageHeader, indexOffset), 16uLL));
		}

		if (not validRange(header_.metaOffset, header_.metaSize, limit, packageContentBaseV2)) {
			return SomeVal<PackageError>(malformed(offsetof(PackageHeader, metaOffset), 16uLL));
		}

		if (not validRange(header_.compDataOffset, header_.compDataSize, limit, packageContentBaseV2)) {
			return SomeVal<PackageError>(malformed(offsetof(PackageHeader, compDataOffset), 16uLL));
		}

		return None;
	}

	template <typename LinkerType, typename LinkedType, typename IndexType, typename BlobType>
	Result<LinkerType, PackageError> linkIndex(ref<BlobType> blob_, ref<const PackageHeader> header_, const u32 indexCrc_) noexcept {

		constexpr auto isV2 = std::is_same_v<IndexType, IndexedV2>;

		const auto indexSize = header_.indexSize;
		if (indexSize % sizeof(IndexType) != 0uLL) {
			return Result<LinkerType, PackageError>::unexpected(malformed(offsetof(PackageHeader, indexSize), 8uLL));
		}

		// Note: `linkIndex` is noexcept, a crafted `indexSize` must not reach the allocation.
		if (indexSize > maxIndexBytes) {
			return Result<LinkerType, PackageError>::unexpected(malformed(offsetof(PackageHeader, indexSize), 8uLL));
		}

		const auto contentSize = static_cast<u64>(computeContentSize(header_));
		const auto indexCount = indexSize / sizeof(IndexType);

		/**/

		auto index = Vector<IndexType> {};
		static_assert(sizeof(typename decltype(index)::value_type) == sizeof(IndexType));
		static_assert(alignof(typename decltype(index)::value_type) == alignof(IndexType));

		// Note: `indexSize` is already bound by the blob size.
		index.resize(indexCount);
		if (indexSize > 0uLL) {
			const auto read = blob_.read(static_cast<streamoff>(header_.indexOffset), index.getByteSpan());
			if (read.size() < indexSize) {
				return Result<LinkerType, PackageError>::unexpected(malformed(header_.indexOffset, indexSize));
			}
		}

		if constexpr (isV2) {
			if (engine::crypto::crc32Of(std::span<const _::byte> { index.getByteSpan().data(), indexSize }) != indexCrc_) {
				return Result<LinkerType, PackageError>::unexpected(malformed(header_.indexOffset, indexSize));
			}
		}

		/**/

		auto linked = typename LinkerType::link_container_type {};

		for (auto i = 0uLL; i < indexCount; ++i) {

			// Note: By-value copy, packed members never bind to references.
			const auto indexed = index[i];
			const auto entryOffset = header_.indexOffset + i * sizeof(IndexType);

			auto data = ::hg::engine::resource::LinkedDataSpan {};
			auto archiveHeader = PackageArchiveHeader {};
			auto check = ArchiveCheck {};
			if constexpr (isV2) {
				data = indexed.entry.data;
				archiveHeader = indexed.entry.header;
				check = ArchiveCheck { indexed.crcSize, indexed.crc32 };

			} else {
				data = indexed.data;
				archiveHeader = indexed.header;
			}

			const auto offset = data.offset;
			const auto size = data.size;
			if (offset < 0 || size < 0 || static_cast<u64>(offset) > contentSize ||
				static_cast<u64>(size) > contentSize - static_cast<u64>(offset)) {
				return Result<LinkerType, PackageError>::unexpected(malformed(entryOffset, sizeof(IndexType)));
			}

			if constexpr (isV2) {
				// Note: The crc range starts at the entry offset and must lie inside the content.
				if (check.crcSize > contentSize - static_cast<u64>(offset)) {
					return Result<LinkerType, PackageError>::unexpected(malformed(entryOffset, sizeof(IndexType)));
				}
			}

			const auto guid = archiveHeader.guid;
			const auto [_, success] = linked.emplace(guid, LinkedType { data, archiveHeader, check });
			if (not success) {
				return Result<LinkerType, PackageError>::unexpected(malformed(entryOffset, sizeof(IndexType)));
			}
		}

		/**/

		return Result<LinkerType, PackageError>::expected(LinkerType { blob_, ::hg::move(linked) });
	}

	template <typename LinkerType, typename LinkedType, typename BlobType>
	Result<LinkerType, PackageError> linkV2(ref<BlobType> blob_, ref<const ActiveSlot> active_) noexcept {

		const auto& slot = active_.slot;
		if (slot.signatureOffset != 0uLL || slot.signatureSize != 0uLL) {
			return Result<LinkerType, PackageError>::unexpected(malformed(offsetof(PackageSlot, signatureOffset), 16uLL));
		}

		// Note: Copy, the slot is packed.
		const auto header = slot.header;
		if (const auto invalid = validateHeaderV2(blob_, header); invalid.has_value()) {
			return Result<LinkerType, PackageError>::unexpected(invalid.value());
		}

		return linkIndex<LinkerType, LinkedType, IndexedV2>(blob_, header, slot.indexCrc32);
	}
}
