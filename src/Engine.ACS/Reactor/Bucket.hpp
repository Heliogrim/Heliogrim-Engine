#pragma once

#include <span>

#include "MessageTable.hpp"
#include "Record.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

// Subjects sort by location (domain in the high bits, then slot), then uid. This is for determinism only: it is NOT
// shown to be memory order (slots are reused at once, regions allocate by class, pooled actors live in pools), so no
// cache locality may be claimed from it until W02.20.8 HandleOrderWalk gates it on an optimized build.

namespace hg::engine::acs {
	struct DomainRange {
		DomainId domain;
		u32 first;
		u32 count;
	};

	/**
	 * Into a message's gathered payloads.
	 */
	struct SubjectRun {
		Target subject;
		u32 first;
		u32 count;
	};

	/**
	 * One per consumed MessageId with records.
	 */
	struct ConsumedRuns {
		MessageId message;
		/** Contiguous M values in sorted order. */
		Vector<std::byte> payloads;
		/** Parallel to the values: which component of a repeated type [18]. */
		Vector<u16> components;
		/** In subject order. */
		Vector<SubjectRun> runs;
	};

	struct Bucketed {
		/** eApplied records in apply order: (location, uid, key, source, counter, message, payload bytes). */
		Vector<ptr<RecordHeader>> applied;
		/** Ranges of `applied` per domain, ascending DomainId. */
		Vector<DomainRange> domains;
		/** Ascending MessageId. */
		Vector<ConsumedRuns> consumed;
	};

	/**
	 * Accumulator records are ignored here; the barrier folds them separately.
	 * Pointers in `applied` point into shardBytes_ and live as long as those bytes.
	 * Subjects of moved actors are re-keyed to their current location before sorting [51] (in the record bytes).
	 */
	[[nodiscard]] Bucketed bucket(
		ref<const MessageTable> table_,
		const std::span<const std::span<std::byte>> shardBytes_,
		ref<const MoveMap> moved_
	);

	/**
	 * records_ is one domain range of Bucketed::applied; every chunk carries that domain, first is relative to records_.
	 * Chunks of about maxRecords_, never splitting one subject [28]. A subject longer than maxRecords_ is one chunk.
	 */
	[[nodiscard]] Vector<DomainRange> cutBySubject(const std::span<const ptr<RecordHeader>> records_, const u32 maxRecords_);
}
