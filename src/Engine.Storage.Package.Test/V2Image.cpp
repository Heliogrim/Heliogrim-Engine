#include "pch.h"

/**/

#include <algorithm>
#include <bit>
#include <cstring>

#include "V2Image.hpp"

import Engine.Crypto;
import Engine.Resource.Blob;
import Engine.Resource.Package;
import Engine.Storage.Package;

using namespace hg;
using namespace hg::engine::resource;

namespace {
	[[nodiscard]] u32 crcOf(std::span<const _::byte> bytes_) {
		return engine::crypto::crc32Of(bytes_);
	}
}

/**/

test::V2Bytes test::buildV2Image(std::span<const V2Archive> archives_, const u64 sequenceA_, const u64 sequenceB_) {
	auto image = V2Bytes(packageContentBaseV2, _::byte {});
	auto entries = Vector<engine::resource::package::IndexedV2> {};

	for (const auto& archive : archives_) {
		const auto offset = static_cast<streamoff>(image.size() - packageContentBaseV2);
		image.insert(image.end(), archive.bytes.begin(), archive.bytes.end());

		auto entry = makeV2Entry(archive.guid, archive.type, offset, static_cast<streamsize>(archive.bytes.size()));
		entry.crcSize = archive.bytes.size();
		entry.crc32 = crcOf({ archive.bytes.data(), archive.bytes.size() });
		entries.push_back(entry);
	}

	/**/

	auto slot = PackageSlot {};
	slot.header = PackageHeader {
		.magicBytes = PackageMagicBytes,
		.magicVersion = PackageMagicVersion[0],
		.endianness = PackageEndianness::eBigEndian,
		.version = currentPackageVersion,
		.guid = {},
		.compression = PackageCompression::eNone,
		.__reserved__ = {},
		.packageSize = 0uLL,
		.inflatedSize = 0uLL,
		.indexOffset = 0uLL,
		.indexSize = 0uLL,
		.metaOffset = 0uLL,
		.metaSize = 0uLL,
		.compDataOffset = 0uLL,
		.compDataSize = 0uLL
	};

	writeV2Slot(image, 0, slot);
	if (sequenceB_ != 0uLL) {
		writeV2Slot(image, 1, slot);
	}

	pointV2SlotAtIndex(image, 0, { entries.data(), entries.size() });
	if (sequenceB_ != 0uLL) {
		pointV2SlotAtIndex(image, 1, { entries.data(), entries.size() });
	}

	auto a = readV2Slot(image, 0);
	a.sequence = sequenceA_;
	writeV2Slot(image, 0, a);

	if (sequenceB_ != 0uLL) {
		auto b = readV2Slot(image, 1);
		b.sequence = sequenceB_;
		writeV2Slot(image, 1, b);
	}

	return image;
}

PackageSlot test::readV2Slot(ref<const V2Bytes> image_, const u8 index_) {
	auto slot = PackageSlot {};
	std::memcpy(&slot, image_.data() + index_ * packageSlotSize, sizeof(slot));
	return slot;
}

void test::writeV2Slot(ref<V2Bytes> image_, const u8 index_, ref<const PackageSlot> slot_) {
	auto slot = slot_;
	slot.crc32 = engine::storage::package::computeSlotCrc(slot);
	std::memcpy(image_.data() + index_ * packageSlotSize, &slot, sizeof(slot));
}

engine::resource::package::IndexedV2 test::makeV2Entry(
	const engine::resource::ArchiveGuid guid_,
	const engine::resource::ArchiveType type_,
	const streamoff offset_,
	const streamsize size_
) {
	auto entry = engine::resource::package::IndexedV2 {};
	entry.entry.data.offset = offset_;
	entry.entry.data.size = size_;
	entry.entry.header.type = type_;
	entry.entry.header.guid = guid_;
	return entry;
}

void test::pointV2SlotAtIndex(ref<V2Bytes> image_, const u8 index_, std::span<const engine::resource::package::IndexedV2> entries_) {
	const auto indexOffset = image_.size();
	const auto indexSize = entries_.size() * sizeof(engine::resource::package::IndexedV2);
	image_.resize(indexOffset + indexSize);
	if (indexSize > 0uLL) {
		std::memcpy(image_.data() + indexOffset, entries_.data(), indexSize);
	}

	/**/

	auto slot = readV2Slot(image_, index_);
	slot.header.packageSize = image_.size() - packageContentBaseV2;
	slot.header.indexOffset = indexOffset;
	slot.header.indexSize = indexSize;
	slot.header.metaOffset = image_.size();
	slot.header.compDataOffset = image_.size();
	slot.indexCrc32 = crcOf({ image_.data() + indexOffset, indexSize });
	writeV2Slot(image_, index_, slot);
}

Vector<engine::resource::package::IndexedV2> test::readV2Entries(ref<const V2Bytes> image_, const u8 index_) {
	auto entries = Vector<engine::resource::package::IndexedV2> {};
	const auto slot = readV2Slot(image_, index_);
	for (auto i = 0uLL; i < slot.header.indexSize / sizeof(engine::resource::package::IndexedV2); ++i) {
		auto entry = engine::resource::package::IndexedV2 {};
		std::memcpy(&entry, image_.data() + slot.header.indexOffset + i * sizeof(entry), sizeof(entry));
		entries.push_back(entry);
	}
	return entries;
}

test::V2Bytes test::makeV1Image(const ArchiveGuid x_, const ArchiveGuid y_, const bool ordered_) {
	constexpr auto headerSize = sizeof(PackageHeader);
	constexpr auto footerSize = sizeof(PackageFooter);
	constexpr auto indexSize = 2uLL * sizeof(engine::resource::package::Indexed);
	auto raw = V2Bytes(headerSize + 16uLL + indexSize + footerSize);
	const auto header = PackageHeader {
		.magicBytes = PackageMagicBytes,
		.magicVersion = PackageMagicVersion[0],
		.endianness = PackageEndianness::eBigEndian,
		.version = 1uLL,
		.guid = {},
		.compression = PackageCompression::eNone,
		.__reserved__ = {},
		.packageSize = 16uLL + indexSize,
		.inflatedSize = 0uLL,
		.indexOffset = headerSize + 16uLL,
		.indexSize = indexSize,
		.metaOffset = headerSize + 16uLL + indexSize,
		.metaSize = 0uLL,
		.compDataOffset = headerSize + 16uLL + indexSize,
		.compDataSize = 0uLL
	};
	const auto footer = PackageFooter {
		.crc32 = {},
		.__reserved__ = {},
		.magicBytes = PackageMagicBytes,
		.magicVersion = PackageMagicVersion[0],
		.endianess = PackageEndianness::eBigEndian
	};
	std::memcpy(raw.data(), &header, headerSize);
	for (auto i = 0uLL; i < 16uLL; ++i) {
		raw[headerSize + i] = static_cast<_::byte>(i < 8uLL ? 'y' : 'x');
	}

	auto entries = std::array { std::pair { 8, x_ }, std::pair { 0, y_ } };
	if (ordered_) {
		std::swap(entries[0], entries[1]);
	}

	auto slot = 0uLL;
	for (const auto& [offset, guid] : entries) {
		auto indexed = engine::resource::package::Indexed {};
		indexed.data.offset = offset;
		indexed.data.size = 8;
		indexed.header.type = ArchiveType::eRaw;
		indexed.header.guid = guid;
		std::memcpy(
			raw.data() + header.indexOffset + (slot++) * sizeof(engine::resource::package::Indexed),
			&indexed,
			sizeof(indexed)
		);
	}
	std::memcpy(raw.data() + headerSize + header.packageSize, &footer, footerSize);
	auto crc = engine::crypto::Crc32 {};
	crc.update({ raw.data(), static_cast<size_t>(headerSize + header.packageSize) });
	const auto value = std::move(crc).finalize();
	const u64 stored = std::endian::native == std::endian::little ? std::byteswap(value) : value;
	std::memcpy(raw.data() + headerSize + header.packageSize, &stored, sizeof(stored));
	return raw;
}

/**/

std::span<_::byte> test::MemBlob::read(const streamoff offset_, mref<std::span<_::byte>> dst_) const {
	if (offset_ < 0 || static_cast<size_t>(offset_) > bytes.size()) {
		return dst_.first(0uz);
	}

	if (offset_ >= failReadFrom && offset_ < failReadTo) {
		return dst_.first(0uz);
	}

	const auto count = std::min(dst_.size(), bytes.size() - static_cast<size_t>(offset_));
	std::copy_n(bytes.begin() + offset_, count, dst_.begin());
	return dst_.first(count);
}

std::span<_::byte> test::MemBlob::write(const streamoff offset_, mref<std::span<_::byte>> src_) {
	if (offset_ < 0 || static_cast<size_t>(offset_) > bytes.size()) {
		return src_.first(0uz);
	}

	auto count = src_.size();
	if (writes++ == failWrite) {
		failed = true;
		count = half ? count / 2uz : 0uz;
	}
	const auto end = static_cast<size_t>(offset_) + count;
	if (end > bytes.size()) {
		bytes.resize(end);
	}

	std::copy_n(src_.begin(), count, bytes.begin() + offset_);
	return src_.first(count);
}

bool test::MemBlob::trim(const size_t tailSize_) {
	bytes.resize(bytes.size() - std::min(bytes.size(), tailSize_));
	return true;
}

u32 test::MemBlob::lastError() const noexcept {
	return failed ? 112u : 0u;
}

streamsize test::MemBlob::size() const noexcept {
	return unknownSize ? streamsize { -1 } : static_cast<streamsize>(bytes.size());
}

Result<Rc<Blob>, engine::io::CommitError> test::MemBlob::beginReplace(const streamsize size_) {
	return Rc<Blob> { Rc<HeapBlob>::create(static_cast<size_t>(std::max(size_, streamsize { 0 }))) };
}

Result<void, engine::io::CommitError> test::MemBlob::finishReplace(mref<Rc<Blob>> replacement_) {
	bytes.assign(static_cast<size_t>(replacement_->size()), _::byte {});
	replacement_->read(0, std::span<_::byte> { bytes });
	return Result<void, engine::io::CommitError>::expected();
}

Result<void, engine::io::CommitError> test::MemBlob::flush() {
	if (flushes++ == failFlush) {
		return Result<void, engine::io::CommitError>::unexpected(
			engine::io::CommitError { .kind = engine::io::CommitError::Kind::eFlushFailed }
		);
	}
	return Result<void, engine::io::CommitError>::expected();
}

void test::MemBlob::clearFaults() {
	writes = 0;
	flushes = 0;
	failWrite = -1;
	failFlush = -1;
	failReadFrom = 0;
	failReadTo = 0;
	half = false;
	failed = false;
	unknownSize = false;
}
