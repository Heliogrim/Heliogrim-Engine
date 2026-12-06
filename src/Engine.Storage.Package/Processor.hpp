#pragma once

#include <Engine.Common/Sal.hpp>

#include "PackageError.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.IO.Dispatcher;
import Engine.Resource.Package;
#endif

namespace hg::engine::storage::package {
	/**/

	struct CommitStats {
		u64 oldSize;
		u64 newSize;

		// Bytes of write I/O issued, including the slot reserve; not the file size.
		u64 written;

		// Set by the append path; false on every replace.
		bool appended;
	};

	/**
	 * Splits `[offset_, offset_ + size_)` into contiguous windows of at most 1 MiB (offset, size).
	 */
	[[nodiscard]] Vector<std::pair<u64, u64>> copyWindows(u64 offset_, u64 size_);

	/**
	 * Commits all pending changes. A v2 package with known types and modest dead space (dead * 2 <= live) is appended to and flipped via the inactive slot; otherwise the complete new package is written into a replacement blob and swapped in.
	 *
	 * On success the file holds the new package and header, footer and linker describe it; a file blob is spent after the swap, so reopen the package by path for further commits.
	 * A flush failure after the swap (`replaced`) counts as swapped.
	 * On failure blob, header, footer and linker are unchanged, so the commit may be retried.
	 */
	[[nodiscard]] Result<void, io::CommitError> commit_package_changes(
		_Inout_ ref<resource::ReadWritePackage> package_,
		_Out_opt_ ptr<CommitStats> stats_ = nullptr
	);

	/**
	 * Rewrites the package to exactly its live bytes (replace path), even without pending changes; same failure contract as `commit_package_changes`.
	 */
	[[nodiscard]] Result<void, io::CommitError> compact_package(
		_Inout_ ref<resource::ReadWritePackage> package_,
		_Out_opt_ ptr<CommitStats> stats_ = nullptr
	);

	/**
	 * Reads every archive's crc range once; the first mismatch is `eChecksum` at the entry's index offset. v1 packages carry no archive crcs and pass.
	 */
	[[nodiscard]] Result<void, PackageError> verify_package_archives(
		_In_ ref<const resource::Blob> blob_,
		_In_ ref<const resource::ReadonlyPackageLinker> linker_
	);
}
