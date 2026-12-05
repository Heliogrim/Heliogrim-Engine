#include "Processor.hpp"

#include <cstring>

#include "Load.hpp"

import Engine.Common;
import Engine.Crypto;
import Engine.IO.Dispatcher;
import Engine.Resource.Archive;
import Engine.Resource.Package;

using namespace hg::engine::storage::package;
using namespace hg::engine::resource::package;
using namespace hg::engine::resource;
using namespace hg;

/**/

namespace {
	using Outcome = Result<void, engine::io::CommitError>;
	using Kind = engine::io::CommitError::Kind;

	constexpr u64 window = 1uLL << 20uLL;
	constexpr u64 headerSize = sizeof(PackageHeader);
	constexpr u64 footerSize = sizeof(PackageFooter);

	[[nodiscard]] Outcome fail(const Kind kind_, const u32 osError_ = 0u) {
		return Outcome::unexpected(engine::io::CommitError { .kind = kind_, .osError = osError_ });
	}

	[[nodiscard]] Optional<u64> checkedAdd(const u64 lhs_, const u64 rhs_) noexcept {
		if (lhs_ > std::numeric_limits<u64>::max() - rhs_) { return Optional<u64> {}; }
		return lhs_ + rhs_;
	}

	// Fills stats_ as far as the commit got: oldSize always, newSize once planned, written up to a failure.
	[[nodiscard]] Outcome replaceInto(ref<ReadWritePackage> package_, ref<CommitStats> stats_, const bool forceReplace_);

	/**/

	// A piece of an archive in the new layout: a range of the old file, or the whole data of a delta archive.
	struct Segment {
		ptr<Archive> delta;
		u64 oldOffset;
		u64 size;
	};

	struct Op {
		u64 where;
		u64 byteCount;
		ptr<Archive> data;
	};

	struct ArchivePlan {
		ptr<ReadWriteLinkedArchive> linked;
		ArchiveGuid guid;
		bool dropped;
		ArchiveType type;
		u64 newOffset;
		u64 newSize;
		Vector<Segment> segments;
		// Old data range (absolute) and the crc of the new bytes, filled while streaming.
		u64 oldBase;
		u64 oldSize;
		u32 crc;
	};

	[[nodiscard]] Outcome appendInto(
		ref<ReadWritePackage> package_,
		ref<CommitStats> stats_,
		ref<Vector<ArchivePlan>> plans_,
		const u64 live_,
		const u64 blobSize_
	);

	/**/

	class Source {
	public:
		Source(ref<const Blob> blob_, const bool crcOn_) :
			_blob(blob_),
			_crcOn(crcOn_),
			_buffer(window) {}

	private:
		ref<const Blob> _blob;
		bool _crcOn;
		u64 _cursor = 0uLL;
		engine::crypto::Crc32 _crc {};
		Vector<_::byte> _buffer;

	public:
		// Feeds the old checksum with the bytes nobody copies, so the source is read exactly once.
		[[nodiscard]] Outcome skipTo(const u64 pos_) {
			if (not _crcOn) { return {}; }
			if (pos_ <= _cursor) { return {}; }
			return this->pass(_cursor, pos_ - _cursor, [](auto) { return Outcome {}; });
		}

		template <typename Fn_>
		[[nodiscard]] Outcome copy(const u64 offset_, const u64 size_, Fn_&& fn_) {
			if (_crcOn) {
				if (auto skipped = this->skipTo(offset_); not skipped.has_value()) { return skipped; }
				return this->pass(offset_, size_, fn_);
			}
			return this->pass(offset_, size_, fn_);
		}

		[[nodiscard]] u32 checksum() && {
			return ::hg::move(_crc).finalize();
		}

	private:
		template <typename Fn_>
		[[nodiscard]] Outcome pass(const u64 offset_, const u64 size_, Fn_&& fn_) {
			auto at = offset_;
			for (const auto& [_, length] : copyWindows(offset_, size_)) {
				std::span<_::byte> dst { _buffer.data(), static_cast<size_t>(length) };
				const auto got = _blob.read(static_cast<streamoff>(at), ::hg::move(dst));
				if (got.size() != length) { return fail(Kind::eDamagedSource); }
				if (_crcOn) {
					_crc.update(got);
					_cursor = at + length;
				}
				if (auto done = fn_(got); not done.has_value()) { return done; }
				at += length;
			}
			return {};
		}
	};

	class Writer {
	public:
		Writer(ref<Blob> blob_, ref<u64> written_) :
			_blob(blob_),
			written(written_) {}

	private:
		ref<Blob> _blob;
		u64 _pos = 0uLL;

	public:
		ref<u64> written;

	public:
		void seek(const u64 pos_) noexcept { _pos = pos_; }

		[[nodiscard]] Outcome write(std::span<_::byte> bytes_) {
			const auto at = _pos;
			if (auto r = this->writeAt(at, bytes_); not r.has_value()) {
				return r;
			}

			_pos = at + bytes_.size();
			return {};
		}

		[[nodiscard]] Outcome writeAt(const u64 pos_, std::span<_::byte> bytes_) {
			const auto length = bytes_.size();
			auto put = _blob.write(static_cast<streamoff>(pos_), ::hg::move(bytes_));
			if (put.size() != length) {
				const auto os = _blob.lastError();
				return fail(os != 0u ? engine::io::commitKindOf(os) : Kind::eDeviceError, os);
			}
			written += length;
			return {};
		}
	};
}

/**/

Vector<std::pair<u64, u64>> engine::storage::package::copyWindows(u64 offset_, u64 size_) {
	auto result = Vector<std::pair<u64, u64>> {};
	while (size_ > 0uLL) {
		const auto length = std::min(size_, window);
		result.emplace_back(offset_, length);
		offset_ += length;
		size_ -= length;
	}
	return result;
}

Result<void, engine::io::CommitError> engine::storage::package::commit_package_changes(
	ref<resource::ReadWritePackage> package_,
	ptr<CommitStats> stats_
) {
	auto stats = CommitStats {};
	auto result = replaceInto(package_, stats, false);
	if (stats_ != nullptr) { *stats_ = stats; }
	return result;
}

Result<void, engine::io::CommitError> engine::storage::package::compact_package(
	ref<resource::ReadWritePackage> package_,
	ptr<CommitStats> stats_
) {
	// The replace path rewrites exactly the live bytes, with or without pending changes.
	auto stats = CommitStats {};
	auto result = replaceInto(package_, stats, true);
	if (stats_ != nullptr) {
		*stats_ = stats;
	}

	return result;
}

Result<void, PackageError> engine::storage::package::verify_package_archives(
	ref<const resource::Blob> blob_,
	ref<const resource::ReadonlyPackageLinker> linker_
) {
	// A v1 file has no per-archive crc; its whole-file crc is the check. Same decision as open.
	if (isV1Package(blob_)) {
		return {};
	}

	// Note: Crc ranges are bound by the packageSize of the slot open selects, not by the blob size (dead bytes follow it).
	auto fellBack = false;
	const auto active = selectActiveSlot(blob_, fellBack);
	if (not active.has_value()) {
		return Result<void, PackageError>::unexpected(active.error());
	}

	const auto activeHeader = active->slot.header;
	const auto limit = checkedAdd(packageContentBaseV2, activeHeader.packageSize);
	const auto total = blob_.size();
	auto buffer = Vector<_::byte>(window);

	for (const auto& [guid, archive] : linker_) {
		const auto offset = archive.data.offset;
		const auto crcSize = archive.check.crcSize;
		const auto start = offset < 0 ? Optional<u64> {} : checkedAdd(packageContentBaseV2, static_cast<u64>(offset));
		const auto end = start ? checkedAdd(*start, crcSize) : Optional<u64> {};

		auto ok = end && limit && *end <= *limit && *end <= static_cast<u64>(std::numeric_limits<s64>::max()) &&
			(total < 0 || *end <= static_cast<u64>(total));
		auto crc = engine::crypto::Crc32 {};
		if (ok) {
			auto at = *start;
			for (const auto& [_, length] : copyWindows(0uLL, crcSize)) {
				const auto got = blob_.read(static_cast<streamoff>(at), std::span<_::byte> { buffer.data(), static_cast<size_t>(length) });
				if (got.size() != length) {
					ok = false;
					break;
				}
				crc.update(got);
				at += length;
			}
		}

		if (ok && ::hg::move(crc).finalize() == archive.check.crc32) {
			continue;
		}

		// The linker keeps no entry positions: find the entry in the active index; the index start is the fallback.
		auto where = 0uLL;
		{
			const auto header = activeHeader;
			where = header.indexOffset;
			const auto indexEnd = checkedAdd(header.indexOffset, header.indexSize);
			// An unknown blob size gives no bound, so the index is capped on its own.
			if (header.indexSize <= maxIndexBytes && indexEnd && (total < 0 || *indexEnd <= static_cast<u64>(total))) {
				auto raw = Vector<_::byte>(static_cast<size_t>(header.indexSize));
				const auto rawRead = blob_.read(static_cast<streamoff>(header.indexOffset), std::span<_::byte> { raw.data(), raw.size() });
				if (rawRead.size() == raw.size()) {
					for (auto i = 0uLL; (i + 1uLL) * sizeof(IndexedV2) <= raw.size(); ++i) {
						auto entry = IndexedV2 {};
						std::memcpy(&entry, raw.data() + i * sizeof(IndexedV2), sizeof(IndexedV2));
						if (entry.entry.header.guid == guid) {
							where = header.indexOffset + i * sizeof(IndexedV2);
							break;
						}
					}
				}
			}
		}

		return Result<void, PackageError>::unexpected(
			PackageError { .kind = PackageError::Kind::eChecksum, .offset = where, .length = sizeof(IndexedV2) }
		);
	}

	return {};
}

/**/

namespace {
	// The index of the new layout; with keepUnchanged_ an archive without changes keeps its stored entry (append).
	[[nodiscard]] Vector<_::byte> buildIndex(ref<const Vector<ArchivePlan>> plans_, const u64 count_, const bool keepUnchanged_) {
		auto index = Vector<_::byte>(count_ * sizeof(IndexedV2));
		auto cursor = 0uLL;
		for (const auto& plan : plans_) {
			if (plan.dropped) {
				continue;
			}

			const auto changed = not keepUnchanged_ || not plan.linked->changes.empty();

			auto indexed = IndexedV2 {};
			indexed.entry.data.offset = changed ? static_cast<streamoff>(plan.newOffset) : plan.linked->data.offset;
			indexed.entry.data.size = changed ? static_cast<streamsize>(plan.newSize) : plan.linked->data.size;
			indexed.entry.header.type = plan.type;
			indexed.entry.header.guid = plan.guid;
			indexed.crcSize = changed ? plan.newSize : plan.linked->check.crcSize;
			indexed.crc32 = changed ? plan.crc : plan.linked->check.crc32;
			indexed.__reserved__ = 0u;
			std::memcpy(index.data() + cursor, &indexed, sizeof(IndexedV2));
			cursor += sizeof(IndexedV2);
		}
		return index;
	}

	[[nodiscard]] PackageSlot buildSlot(
		ref<const PackageHeader> header_,
		ref<const SlotState> state_,
		ref<const Vector<_::byte>> index_,
		const u64 live_,
		const u32 parentCrc_
	) {
		auto slot = PackageSlot {};
		slot.header = header_;
		slot.sequence = state_.sequence + 1uLL;
		slot.liveBytes = live_;
		slot.indexCrc32 = engine::crypto::crc32Of(std::span<const _::byte> { index_.data(), index_.size() });
		slot.parentCrc32 = parentCrc_;
		slot.signatureOffset = 0uLL;
		slot.signatureSize = 0uLL;
		slot.crc32 = computeSlotCrc(slot);
		return slot;
	}

	// Append path only: checks the stored crc of every changed archive that keeps (copies) part of its old bytes.
	[[nodiscard]] Outcome checkOldBytes(
		ref<const Vector<ArchivePlan>> plans_,
		ref<const Blob> blob_,
		const u64 oldBase_,
		const u64 oldContent_
	) {
		auto part = Vector<_::byte> {};
		for (const auto& plan : plans_) {
			if (plan.dropped) {
				continue;
			}

			const auto& check = plan.linked->check;
			if (plan.linked->changes.empty()) {
				continue;
			}

			// A delta that replaces the archive completely copies nothing, so damaged old bytes do not matter.
			const auto copies = std::ranges::any_of(
				plan.segments,
				[](ref<const Segment> segment_) { return segment_.delta == nullptr && segment_.size != 0uLL; }
			);
			if (not copies) {
				continue;
			}

			const auto crcEnd = checkedAdd(plan.oldBase - oldBase_, check.crcSize);
			if (not crcEnd || *crcEnd > oldContent_) {
				return fail(Kind::eDamagedSource);
			}

			auto crc = engine::crypto::Crc32 {};
			part.resize(std::min(window, check.crcSize));
			auto at = plan.oldBase;
			for (const auto& [_, length] : copyWindows(0uLL, check.crcSize)) {
				const auto got = blob_.read(static_cast<streamoff>(at), std::span<_::byte> { part.data(), static_cast<size_t>(length) });
				if (got.size() != length) {
					return fail(Kind::eDamagedSource);
				}

				crc.update(got);
				at += length;
			}
			if (::hg::move(crc).finalize() != check.crc32) {
				return fail(Kind::eDamagedSource);
			}
		}
		return {};
	}

	[[nodiscard]] Outcome appendInto(
		ref<ReadWritePackage> package_,
		ref<CommitStats> stats_,
		ref<Vector<ArchivePlan>> plans_,
		const u64 live_,
		const u64 blobSize_
	) {
		auto& header = package_.getHeader();
		auto& linker = package_.getLinker();
		auto& blob = linker.getStorage();
		const auto state = package_.getSlotState();

		auto count = 0uLL;
		auto appendData = 0uLL;
		auto pending = false;
		for (const auto& plan : plans_) {
			if (plan.dropped) {
				pending = true;
				continue;
			}
			++count;
			if (not plan.linked->changes.empty()) {
				pending = true;
				appendData += plan.newSize;
			}
		}

		// Nothing changed: no write, no flip.
		stats_.newSize = blobSize_;
		if (not pending) {
			return {};
		}

		stats_.newSize = blobSize_ + appendData + count * sizeof(IndexedV2);

		// Only bytes at or past the current end are written, so every byte the active slot names stays intact.
		auto writer = Writer { blob, stats_.written };
		writer.seek(blobSize_);
		auto source = Source { blob, false };
		auto at = blobSize_;

		auto buffer = Vector<_::byte> {};
		for (auto& plan : plans_) {
			if (plan.dropped || plan.linked->changes.empty()) {
				continue;
			}

			plan.newOffset = at - packageContentBaseV2;
			auto crc = engine::crypto::Crc32 {};
			auto emit = [&](std::span<_::byte> bytes_) {
				crc.update(bytes_);
				return writer.write(bytes_);
			};
			for (const auto& segment : plan.segments) {
				if (segment.delta == nullptr) {
					if (auto r = source.copy(segment.oldOffset, segment.size, emit); not r.has_value()) {
						return r;
					}

					continue;
				}

				segment.delta->seek(0);
				buffer.resize(std::min(segment.size, window));
				for (const auto& [_, length] : copyWindows(0uLL, segment.size)) {
					std::span<_::byte> part { buffer.data(), static_cast<size_t>(length) };
					segment.delta->serializeBytes(part, ArchiveStreamMode::eLoad);
					if (segment.delta->hasError()) {
						return fail(Kind::eDamagedSource);
					}

					if (auto r = emit(part); not r.has_value()) {
						return r;
					}
				}
			}
			plan.crc = ::hg::move(crc).finalize();
			at += plan.newSize;
		}

		auto index = buildIndex(plans_, count, true);
		const auto indexOffset = at;
		if (auto r = writer.write(index); not r.has_value()) {
			return r;
		}

		at += index.size();
		if (auto r = blob.flush(); not r.has_value()) {
			return r;
		}

		auto newHeader = header;
		newHeader.version = currentPackageVersion;
		newHeader.indexOffset = indexOffset;
		newHeader.indexSize = index.size();
		newHeader.packageSize = at - packageContentBaseV2;

		const auto slot = buildSlot(newHeader, state, index, live_, state.crc32);

		// Reserved before the slot write so nothing after it allocates; memory then always follows the disk.
		auto dropped = Vector<ArchiveGuid> {};
		dropped.reserve(plans_.size());

		// The slot is the one the active slot does not name; a torn write leaves it failing its crc.
		const auto target = u8 { state.active == 0u ? u8 { 1u } : u8 { 0u } };
		auto page = Vector<_::byte>(sizeof(PackageSlot));
		std::memcpy(page.data(), &slot, sizeof(PackageSlot));
		if (auto r = writer.writeAt(target * packageSlotSize, std::span<_::byte> { page.data(), page.size() }); not r.has_value()) {
			return r;
		}

		// A failed flush leaves the slot's fate open: the in-memory state stays on the old generation.
		if (auto r = blob.flush(); not r.has_value()) {
			return r;
		}

		header = newHeader;
		package_.getSlotState() = SlotState {
			.sequence = slot.sequence, .liveBytes = slot.liveBytes, .crc32 = slot.crc32, .active = target
		};
		for (auto& plan : plans_) {
			if (plan.dropped) {
				dropped.push_back(plan.guid);
				continue;
			}
			if (plan.linked->changes.empty()) {
				continue;
			}

			plan.linked->data.offset = static_cast<streamoff>(plan.newOffset);
			plan.linked->data.size = static_cast<streamsize>(plan.newSize);
			plan.linked->header.type = plan.type;
			plan.linked->check = ArchiveCheck { plan.newSize, plan.crc };
			plan.linked->changes.clear();
		}
		for (const auto& guid : dropped) {
			linker.drop(guid);
		}

		stats_.appended = true;
		return {};
	}

	[[nodiscard]] Outcome replaceInto(ref<ReadWritePackage> package_, ref<CommitStats> stats_, const bool forceReplace_) {
		auto& header = package_.getHeader();
		auto& linker = package_.getLinker();
		auto& blob = linker.getStorage();

		// Plan: validate the old layout, compute the new one; nothing is written or changed yet.

		// An archive of a type this build cannot write back would be lost silently: refuse before anything else.
		for (const auto& linked : linker) {
			if (not isKnownArchiveType(linked.second.header.type)) {
				return fail(Kind::eRefused);
			}
		}

		const bool creation = blob.size() == 0;
		const bool v1src = not creation && header.version < 2uLL;
		const bool v2src = not creation && not v1src;
		const u64 oldBase = v2src ? packageContentBaseV2 : headerSize;

		u64 oldContent = 0uLL, oldFooterOffset = 0uLL, oldTailOffset = 0uLL, oldTailSize = 0uLL;
		u64 rangeLow = 0uLL, rangeHigh = 0uLL;
		if (v1src) {
			// An index (0, 0) is absent: no content, the index slot sits right after the header.
			const auto noIndex = header.indexOffset == 0uLL && header.indexSize == 0uLL;
			const auto indexOffset = noIndex ? headerSize : header.indexOffset;
			if (indexOffset < headerSize) {
				return fail(Kind::eDamagedSource);
			}

			const auto footerOffset = checkedAdd(headerSize, header.packageSize);
			const auto footerEnd = footerOffset ? checkedAdd(*footerOffset, footerSize) : Optional<u64> {};
			const auto indexEnd = checkedAdd(indexOffset, header.indexSize);
			if (not footerEnd || *footerEnd > static_cast<u64>(std::numeric_limits<s64>::max())) {
				return fail(Kind::eDamagedSource);
			}

			const auto sourceSize = blob.size() < 0 ? *footerEnd : static_cast<u64>(blob.size());
			if (*footerEnd > sourceSize || not indexEnd || *indexEnd > *footerOffset) {
				return fail(Kind::eDamagedSource);
			}

			oldContent = indexOffset - headerSize;
			oldFooterOffset = *footerOffset;
			oldTailOffset = *indexEnd;
			oldTailSize = *footerOffset - *indexEnd;
			rangeLow = oldTailOffset;
			rangeHigh = oldFooterOffset;
			stats_.oldSize = *footerEnd;

		} else if (v2src) {
			const auto limit = checkedAdd(packageContentBaseV2, header.packageSize);
			if (not limit || *limit > static_cast<u64>(std::numeric_limits<s64>::max())) {
				return fail(Kind::eDamagedSource);
			}

			const auto sourceSize = blob.size() < 0 ? *limit : static_cast<u64>(blob.size());
			if (*limit > sourceSize) {
				return fail(Kind::eDamagedSource);
			}

			oldContent = header.packageSize;
			rangeLow = packageContentBaseV2;
			rangeHigh = *limit;
			stats_.oldSize = sourceSize;
		}

		// Old meta and comp data are copied from wherever they are; an empty range needs no bytes.
		auto oldRange = [&](const u64 offset_, const u64 size_) -> bool {
			if (size_ == 0uLL) {
				return true;
			}

			const auto end = checkedAdd(offset_, size_);
			return end && offset_ >= rangeLow && *end <= rangeHigh;
		};
		if (
			not creation &&
			(not oldRange(header.metaOffset, header.metaSize) || not oldRange(header.compDataOffset, header.compDataSize))
		) {
			return fail(Kind::eDamagedSource);
		}

		auto plans = Vector<ArchivePlan> {};
		auto newContent = 0uLL;
		auto kept = 0uLL;
		for (auto& linked : linker) {
			auto& archive = linked.second;
			const auto oldOffset = archive.data.offset;
			const auto oldSize = archive.data.size;
			if (oldOffset < 0 || oldSize < 0) {
				return fail(Kind::eDamagedSource);
			}

			const auto oldEnd = checkedAdd(static_cast<u64>(oldOffset), static_cast<u64>(oldSize));
			if (not oldEnd || *oldEnd > oldContent) {
				return fail(Kind::eDamagedSource);
			}

			auto plan = ArchivePlan {
				.linked = &archive,
				.guid = linked.first,
				.dropped = false,
				.type = archive.header.type,
				.newOffset = newContent,
				.newSize = 0uLL,
				.segments = {},
				.oldBase = oldBase + static_cast<u64>(oldOffset),
				.oldSize = static_cast<u64>(oldSize),
				.crc = 0u
			};

			auto ops = Vector<Op> {};
			for (auto& change : archive.changes) {
				auto ok = true;
				change.apply(
					Overloaded {
						[&](ref<const ArchiveDeltaAdd> add_) {
							ok = ok && oldSize == 0 && add_.where == 0;
							ops.emplace_back(0uLL, 0uLL, &add_.sizedData);
						},
						[&](ref<const ArchiveDeltaReplace> replace_) {
							ok = ok && replace_.where >= 0 && replace_.byteCount >= 0;
							ops.emplace_back(
								static_cast<u64>(replace_.where),
								static_cast<u64>(replace_.byteCount),
								&replace_.withSizedData
							);
						},
						[&](ref<const ArchiveDeltaDrop> drop_) {
							ok = ok && drop_.where == 0 && drop_.byteCount == oldSize;
							plan.dropped = true;
						}
					}
				);
				if (not ok) { return fail(Kind::eDamagedSource); }
			}

			if (plan.dropped) {
				plans.emplace_back(::hg::move(plan));
				continue;
			}

			std::ranges::stable_sort(ops, {}, &Op::where);
			const auto base = plan.oldBase;
			auto cursor = 0uLL;
			auto push = [&](const Segment segment_) -> bool {
				if (segment_.size == 0uLL) {
					return true;
				}

				const auto next = checkedAdd(plan.newSize, segment_.size);
				if (not next) {
					return false;
				}

				plan.newSize = *next;
				plan.segments.push_back(segment_);
				return true;
			};
			for (const auto& op : ops) {
				const auto end = checkedAdd(op.where, op.byteCount);
				if (op.where < cursor || not end || *end > static_cast<u64>(oldSize)) {
					return fail(Kind::eDamagedSource);
				}

				const auto inserted = op.data->totalSize();
				if (
					inserted < 0 ||
					not push({ nullptr, base + cursor, op.where - cursor }) ||
					not push({ op.data, 0uLL, static_cast<u64>(inserted) })
				) {
					return fail(Kind::eDamagedSource);
				}

				// A delta can retype the archive, so its type is checked like the linked one.
				if (not isKnownArchiveType(op.data->type())) {
					return fail(Kind::eRefused);
				}

				plan.type = op.data->type();
				cursor = *end;
			}
			if (not push({ nullptr, base + cursor, static_cast<u64>(oldSize) - cursor })) {
				return fail(Kind::eDamagedSource);
			}

			const auto next = checkedAdd(newContent, plan.newSize);
			if (not next) {
				return fail(Kind::eDamagedSource);
			}

			newContent = *next;
			++kept;
			plans.push_back(::hg::move(plan));
		}

		const auto newIndexSize = kept * sizeof(IndexedV2);
		const auto metaSize = creation ? 0uLL : header.metaSize;
		const auto compSize = creation ? 0uLL : header.compDataSize;
		const auto newPackage = checkedAdd(newContent, newIndexSize).and_then(
			[&](u64 v_) { return checkedAdd(v_, metaSize); }
		).and_then(
			[&](u64 v_) { return checkedAdd(v_, compSize); }
		);

		const auto newTotal = newPackage.and_then([](u64 v_) { return checkedAdd(v_, packageContentBaseV2); });
		if (not newTotal || *newTotal > static_cast<u64>(std::numeric_limits<s64>::max())) {
			return fail(Kind::eDamagedSource);
		}

		// Append unless it would leave more than half of the live bytes as dead space (decided before any byte is written).
		if (v2src && not forceReplace_ && blob.size() > 0) {
			auto appendData = 0uLL;
			for (const auto& plan : plans) {
				if (not plan.dropped && not plan.linked->changes.empty()) {
					appendData += plan.newSize;
				}
			}
			const auto blobSize = static_cast<u64>(blob.size());
			const auto after = checkedAdd(blobSize, appendData).and_then([&](u64 v_) { return checkedAdd(v_, newIndexSize); });
			if (after && *after <= static_cast<u64>(std::numeric_limits<s64>::max())) {
				const auto deadAfter = *after > packageContentBaseV2 + *newPackage ? *after - packageContentBaseV2 - *newPackage : 0uLL;
				if (deadAfter <= std::numeric_limits<u64>::max() / 2uLL && deadAfter * 2uLL <= *newPackage) {
					// Replace checks the crcs while copying; append copies old bytes verbatim, so check them before any write.
					if (auto r = checkOldBytes(plans, blob, oldBase, oldContent); not r.has_value()) {
						return r;
					}

					return appendInto(package_, stats_, plans, *newPackage, blobSize);
				}
			}
		}

		const auto newIndexOffset = packageContentBaseV2 + newContent;
		stats_.newSize = *newTotal;

		auto newHeader = header;
		newHeader.version = currentPackageVersion;
		newHeader.indexOffset = newIndexOffset;
		newHeader.indexSize = newIndexSize;
		newHeader.packageSize = *newPackage;
		newHeader.metaOffset = metaSize != 0uLL ? newIndexOffset + newIndexSize : 0uLL;
		newHeader.metaSize = metaSize;
		newHeader.compDataOffset = compSize != 0uLL ? newIndexOffset + newIndexSize + metaSize : 0uLL;
		newHeader.compDataSize = compSize;

		// v1 only: the whole-file crc is fed while copying when the old file is read front to back, else it is verified up front.
		auto monotonic = true;
		{
			auto previousEnd = 0uLL;
			auto track = [&](const u64 offset_, const u64 size_) {
				if (size_ == 0uLL) { return; }
				monotonic = monotonic && offset_ >= previousEnd;
				previousEnd = offset_ + size_;
			};
			for (const auto& plan : plans) {
				for (const auto& segment : plan.segments) {
					if (segment.delta == nullptr) { track(segment.oldOffset, segment.size); }
				}
			}
			track(header.metaOffset, metaSize);
			track(header.compDataOffset, compSize);
		}
		// Only copied bytes need the old crc; a header-and-footer stub (BlobPack) has nothing to keep and a blank crc.
		const auto verify = v1src && (oldContent != 0uLL || oldTailSize != 0uLL);
		if (verify && not monotonic) {
			if (not verifyChecksum(blob, header, package_.getFooter()).has_value()) {
				return fail(Kind::eDamagedSource);
			}
		}

		/**/

		// Stream

		auto begun = blob.beginReplace(static_cast<streamsize>(*newTotal));
		if (not begun.has_value()) {
			return Outcome::unexpected(::hg::move(begun).error());
		}

		auto replacement = ::hg::move(begun).value();
		auto writer = Writer { *replacement, stats_.written };
		// The blob rejects gaps, so reserve the slot pages up front; the real pages are written last.
		{
			auto reserve = Vector<_::byte>(packageContentBaseV2);
			if (auto r = writer.writeAt(0uLL, std::span<_::byte> { reserve.data(), reserve.size() }); not r.has_value()) {
				return r;
			}
		}
		writer.seek(packageContentBaseV2);
		auto source = Source { blob, verify && monotonic };

		auto buffer = Vector<_::byte> {};
		for (auto& plan : plans) {
			if (plan.dropped) {
				continue;
			}

			auto oldCrc = engine::crypto::Crc32 {};
			auto newCrc = engine::crypto::Crc32 {};
			auto emit = [&](std::span<_::byte> bytes_) {
				newCrc.update(bytes_);
				return writer.write(bytes_);
			};

			// Per-archive old check (v2): every byte of the old range is read once, copied or not.
			auto cursor = plan.oldBase;
			auto feedTo = [&](const u64 pos_) -> Outcome {
				if (not v2src || pos_ <= cursor) {
					return {};
				}

				auto r = source.copy(cursor, pos_ - cursor, [&](std::span<_::byte> b_) {
					oldCrc.update(b_);
					return Outcome {};
				});
				cursor = pos_;
				return r;
			};

			for (const auto& segment : plan.segments) {
				if (segment.delta == nullptr) {
					if (auto r = feedTo(segment.oldOffset); not r.has_value()) {
						return r;
					}

					auto r = source.copy(
						segment.oldOffset,
						segment.size,
						[&](std::span<_::byte> b_) {
							if (v2src) {
								oldCrc.update(b_);
							}

							return emit(b_);
						}
					);
					if (not r.has_value()) {
						return r;
					}

					cursor = segment.oldOffset + segment.size;
					continue;
				}

				segment.delta->seek(0);
				buffer.resize(std::min(segment.size, window));
				for (const auto& [_, length] : copyWindows(0uLL, segment.size)) {
					std::span<_::byte> part { buffer.data(), static_cast<size_t>(length) };
					segment.delta->serializeBytes(part, ArchiveStreamMode::eLoad);
					if (segment.delta->hasError()) {
						return fail(Kind::eDamagedSource);
					}

					if (auto r = emit(part); not r.has_value()) {
						return r;
					}
				}
			}

			if (v2src) {
				if (auto r = feedTo(plan.oldBase + plan.oldSize); not r.has_value()) {
					return r;
				}

				const auto& check = plan.linked->check;
				if (check.crcSize == plan.oldSize && ::hg::move(oldCrc).finalize() != check.crc32) {
					return fail(Kind::eDamagedSource);
				}
			}
			plan.crc = ::hg::move(newCrc).finalize();
		}

		auto index = buildIndex(plans, kept, false);

		if (auto r = writer.write(index); not r.has_value()) {
			return r;
		}
		auto passThrough = [&](std::span<_::byte> b_) { return writer.write(b_); };
		if (auto r = source.copy(header.metaOffset, metaSize, passThrough); not r.has_value()) {
			return r;
		}
		if (auto r = source.copy(header.compDataOffset, compSize, passThrough); not r.has_value()) {
			return r;
		}

		if (verify && monotonic) {
			if (auto r = source.skipTo(oldFooterOffset); not r.has_value()) {
				return r;
			}
			if (::hg::move(source).checksum() != readChecksum(package_.getFooter())) {
				return fail(Kind::eDamagedSource);
			}
		}

		// Slot A carries the commit, slot B stays zero until a later commit alternates into it.
		const auto state = package_.getSlotState();
		const auto slot = buildSlot(newHeader, state, index, *newPackage, v2src ? state.crc32 : 0u);

		auto pages = Vector<_::byte>(2uLL * packageSlotSize);
		std::memcpy(pages.data(), &slot, sizeof(PackageSlot));
		if (auto r = writer.writeAt(0uLL, std::span<_::byte> { pages.data(), pages.size() }); not r.has_value()) {
			return r;
		}

		// Reserved before the swap so nothing after it allocates.
		auto dropped = Vector<ArchiveGuid> {};
		dropped.reserve(plans.size());

		// A flush failure after the swap still leaves the new file in place, so the state below must follow it.
		auto finished = blob.finishReplace(::hg::move(replacement));
		if (not finished.has_value() && not finished.error().replaced) {
			return finished;
		}

		/**/

		// Apply

		header = newHeader;
		package_.getSlotState() = SlotState { .sequence = slot.sequence, .liveBytes = slot.liveBytes, .crc32 = slot.crc32, .active = 0u };
		for (auto& plan : plans) {
			if (plan.dropped) {
				dropped.push_back(plan.guid);
				continue;
			}
			plan.linked->data.offset = static_cast<streamoff>(plan.newOffset);
			plan.linked->data.size = static_cast<streamsize>(plan.newSize);
			plan.linked->header.type = plan.type;
			plan.linked->check = ArchiveCheck { plan.newSize, plan.crc };
			plan.linked->changes.clear();
		}
		for (const auto& guid : dropped) {
			linker.drop(guid);
		}
		return finished;
	}
}
