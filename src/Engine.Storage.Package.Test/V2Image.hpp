#pragma once

#include <span>

import Engine.Common;
import Engine.IO.Dispatcher;
import Engine.Reflect;
import Engine.Resource.Archive;
import Engine.Resource.Blob;
import Engine.Resource.Package;

namespace hg::test {
	using V2Bytes = Vector<_::byte>;

	struct V2Archive {
		engine::resource::ArchiveGuid guid;
		engine::resource::ArchiveType type;
		V2Bytes bytes;
	};

	/**/

	/* Growable heap blob with in-memory replace and fault hooks; a failing write may land its first half. */
	class MemBlob final :
		public InheritMeta<MemBlob, engine::resource::Blob> {
	public:
		V2Bytes bytes;

	public:
		s64 writes = 0;
		s64 flushes = 0;
		s64 failWrite = -1;
		s64 failFlush = -1;
		bool half = false;
		bool failed = false;
		/* Reads starting in [failReadFrom, failReadTo) return nothing. */
		streamoff failReadFrom = 0;
		streamoff failReadTo = 0;
		/* size() reports -1 (unknown), as a stream-backed blob would. */
		bool unknownSize = false;

	public:
		std::span<_::byte> read(streamoff offset_, mref<std::span<_::byte>> dst_) const override;

		std::span<_::byte> write(streamoff offset_, mref<std::span<_::byte>> src_) override;

		bool trim(size_t tailSize_) override;

		[[nodiscard]] u32 lastError() const noexcept override;

		[[nodiscard]] streamsize size() const noexcept override;

		[[nodiscard]] Result<Rc<engine::resource::Blob>, engine::io::CommitError> beginReplace(streamsize size_) override;

		[[nodiscard]] Result<void, engine::io::CommitError> finishReplace(mref<Rc<engine::resource::Blob>> replacement_) override;

		[[nodiscard]] Result<void, engine::io::CommitError> flush() override;

		void clearFaults();
	};

	/* Slot A at 0, slot B at 4096 (zero when `sequenceB_` is 0), content from 8192, then the index. Both slots name the same index. */
	[[nodiscard]] V2Bytes buildV2Image(std::span<const V2Archive> archives_, u64 sequenceA_, u64 sequenceB_);

	[[nodiscard]] engine::resource::PackageSlot readV2Slot(ref<const V2Bytes> image_, u8 index_);

	/* Rewrites the slot with its crc recomputed. */
	void writeV2Slot(ref<V2Bytes> image_, u8 index_, ref<const engine::resource::PackageSlot> slot_);

	[[nodiscard]] engine::resource::package::IndexedV2 makeV2Entry(
		engine::resource::ArchiveGuid guid_,
		engine::resource::ArchiveType type_,
		streamoff offset_,
		streamsize size_
	);

	/* The index entries slot `index_` points at. */
	[[nodiscard]] Vector<engine::resource::package::IndexedV2> readV2Entries(ref<const V2Bytes> image_, u8 index_);

	/* A v1 image: content y(8) at 0 and x(8) at 8, footer with the whole-file crc. `ordered_` lists y before x in the index. */
	[[nodiscard]] V2Bytes makeV1Image(engine::resource::ArchiveGuid x_, engine::resource::ArchiveGuid y_, bool ordered_);

	/* Appends a fresh index to the image and points the slot at it (sizes and crc resealed). */
	void pointV2SlotAtIndex(ref<V2Bytes> image_, u8 index_, std::span<const engine::resource::package::IndexedV2> entries_);
}
