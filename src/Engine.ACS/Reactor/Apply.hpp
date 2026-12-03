#pragma once

#include <span>

#include "Bucket.hpp"
#include "MessageTable.hpp"
#include "Record.hpp"
#include "ShardBuffers.hpp"
#include "Target.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
	/** alive false: the subject is gone; alive true and null: the shape lacks the component. */
	struct ResolvedComponent {
		ptr<void> component;
		bool alive;
	};

	/** message_.component is the tag. */
	using ComponentResolver = FnRef<ResolvedComponent(Target subject_, ref<const MessageInfo> message_, u16 component_)>;

	struct ApplyCounters {
		u64 applied = 0u;
		/** Dropped: subject destroyed. */
		u64 staleSubject = 0u;
		/** Dropped: nobody answers. */
		u64 unanswered = 0u;
		/** Task 8. */
		u64 folded = 0u;
	};

	/**
	 * The one resolve-drop-count step of applyRecords and foldCombined: a dropped message is counted and gives nullptr.
	 */
	[[nodiscard]] ptr<void> resolveOrCountDrop(
		const ComponentResolver resolve_,
		const Target subject_,
		ref<const MessageInfo> info_,
		const u16 component_,
		ref<ApplyCounters> counters_
	);

	/**
	 * Applies one range of Bucketed::applied (a domain, or a chunk of cutBySubject), in the given (sorted) order.
	 * Calls touched_ once per applied record.
	 */
	void applyRecords(
		ref<const MessageTable> table_,
		const std::span<const ptr<RecordHeader>> records_,
		const ComponentResolver resolve_,
		const FnRef<void(Target subject_, ComponentTag component_)> touched_,
		ref<ApplyCounters> counters_
	);

	class AccumulatorWriter;

	struct BarrierResult {
		/** `applied` and `domains` are emptied: they pointed into the drained bytes. Consumed runs own their payloads. */
		Bucketed bucketed;
		ApplyCounters counters;
	};

	/**
	 * Single-threaded reference barrier: drain, combine, fold accumulators, bucket, apply applied records (accumulators before applied methods).
	 * Consumed records stay in `bucketed`.
	 */
	[[nodiscard]] BarrierResult runApplyBarrier(
		ref<const MessageTable> table_,
		ref<ShardBuffers<std::byte>> records_,
		const std::span<AccumulatorWriter> accumulators_,
		ref<const MoveMap> moved_,
		const ComponentResolver resolve_,
		const FnRef<void(Target subject_, ComponentTag component_)> touched_
	);
}
