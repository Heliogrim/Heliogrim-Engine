#pragma once

#include <Engine.Common/Sal.hpp>

#include "PackageError.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Resource.Package;
#endif

namespace hg::engine::storage::package {
	class PackageLoadPipeline {};

	/**/

	[[nodiscard]] Result<resource::PackageHeader, PackageError> readHeader(_In_ ref<const resource::Blob> blob_) noexcept;

	[[nodiscard]] Result<resource::ReadonlyPackageLinker, PackageError> readLinker(
		_In_ ref<const resource::Blob> blob_,
		_In_ cref<resource::PackageHeader> header_
	) noexcept;

	[[nodiscard]] Result<resource::ReadWritePackageLinker, PackageError> readLinker(
		_In_ ref<resource::Blob> blob_,
		_In_ cref<resource::PackageHeader> header_
	) noexcept;

	struct ActiveSlot {
		resource::PackageSlot slot;
		u8 index;
	};

	/**
	 * Crc32 over the slot bytes before its `crc32` field
	 */
	[[nodiscard]] u32 computeSlotCrc(_In_ ref<const resource::PackageSlot> slot_) noexcept;

	/**
	 * The first 16 raw bytes at `offset_` read as a header prefix (magic, endianness, version); `None` when unreadable.
	 */
	[[nodiscard]] Opt<resource::PackageHeader> probeHead(_In_ ref<const resource::Blob> blob_, const streamoff offset_) noexcept;

	/**
	 * Whether open treats the blob as v1: magic plus version 1 at offset 0, or an unreadable head
	 */
	[[nodiscard]] bool isV1Package(_In_ ref<const resource::Blob> blob_) noexcept;

	/**
	 * Upper bound of an index in bytes, loader and verify pass alike
	 */
	inline constexpr u64 maxIndexBytes = 256uLL << 20uLL;

	/**
	 * The valid slot (magic, endianness, version, crc) with the higher sequence; slot A on a tie.
	 * No valid slot is `eMalformed`, unless a slot with a newer version is present (`eNewer`).
	 */
	[[nodiscard]] Result<ActiveSlot, PackageError> readActiveSlot(_In_ ref<const resource::Blob> blob_) noexcept;

	/**
	 * The slot other than `active_`, when it passes magic, version and slot crc; `eMalformed` otherwise.
	 */
	[[nodiscard]] Result<ActiveSlot, PackageError> readFallbackSlot(
		_In_ ref<const resource::Blob> blob_,
		_In_ ref<const ActiveSlot> active_
	) noexcept;

	/**
	 * The slot open uses: the newest valid slot, or the other one when the newest slot's index is bad (`fellBack_` set).
	 */
	[[nodiscard]] Result<ActiveSlot, PackageError> selectActiveSlot(
		_In_ ref<const resource::Blob> blob_,
		_Out_ ref<bool> fellBack_
	) noexcept;

	/**
	 * Header sanity, index crc and index link of a v2 package; reads nothing but the index.
	 */
	[[nodiscard]] Result<resource::ReadonlyPackageLinker, PackageError> readLinker(
		_In_ ref<const resource::Blob> blob_,
		_In_ ref<const ActiveSlot> active_
	) noexcept;

	[[nodiscard]] Result<resource::ReadWritePackageLinker, PackageError> readLinker(
		_In_ ref<resource::Blob> blob_,
		_In_ ref<const ActiveSlot> active_
	) noexcept;

	[[nodiscard]] Result<resource::PackageFooter, PackageError> readFooter(
		_In_ ref<const resource::Blob> blob_,
		_In_ ref<const resource::PackageHeader> header_
	) noexcept;

	/**/

	/**
	 * Crc32 over `[0, length_)` of the blob
	 */
	[[nodiscard]] Result<u32, PackageError> computeChecksum(
		_In_ ref<const resource::Blob> blob_,
		_In_ const streamsize length_
	);

	/**
	 * The checksum as stored by the writer (bytes 4..7 of the field, big-endian)
	 */
	[[nodiscard]] u32 readChecksum(_In_ ref<const resource::PackageFooter> footer_) noexcept;

	/**
	 * Fails with `eChecksum` when the stored checksum does not match the content
	 */
	[[nodiscard]] Result<void, PackageError> verifyChecksum(
		_In_ ref<const resource::Blob> blob_,
		_In_ ref<const resource::PackageHeader> header_,
		_In_ ref<const resource::PackageFooter> footer_
	);
}
