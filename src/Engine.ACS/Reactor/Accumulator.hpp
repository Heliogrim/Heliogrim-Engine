#pragma once

#include <span>

#include "Apply.hpp"
#include "MessageTable.hpp"
#include "Record.hpp"
#include "RecordBuffer.hpp"
#include "Target.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
	struct AccumulatorKey {
	public:
		[[nodiscard]] bool operator==(const AccumulatorKey&) const noexcept = default;

	public:
		Target subject;
		MessageId field;
		u16 component;
	};

	struct AccumulatorKeyHash {
	public:
		[[nodiscard]] u64 operator()(const AccumulatorKey& key_) const noexcept;
	};

	struct Combined {
		AccumulatorKey key;
		/** Into CombinedSet::values (or the writer's values). */
		u32 valueOffset;
	};

	/** Entries sorted (location, uid, field, component). */
	struct CombinedSet {
		Vector<Combined> entries;
		Vector<std::byte> values;
	};

	/**
	 * One per shard; combines as it goes [32]. Sum, Min and Max ignore the sender's source and counter; MaxBy and MinBy store them with the record.
	 */
	class AccumulatorWriter {
	private:
		friend CombinedSet combineShards(ref<const MessageTable>, std::span<AccumulatorWriter>, ref<const MoveMap>);

	public:
		explicit AccumulatorWriter(ref<const MessageTable> table_);

	public:
		void add(
			ref<Sender> sender_,
			const Target subject_,
			const MessageId field_,
			const std::span<const std::byte> value_,
			const u16 component_ = 0u
		);

		/** Distinct (subject, field, component) triples. */
		[[nodiscard]] u32 size() const noexcept;

	private:
		ptr<const MessageTable> _table;
		Vector<Combined> _entries;
		Vector<std::byte> _values;
		DenseMap<AccumulatorKey, u32, AccumulatorKeyHash> _index;
		/** Partial of the value being added, for MaxBy and MinBy. */
		Vector<std::byte> _scratch;

	private:
		[[nodiscard]] std::span<const Combined> entries() const noexcept;

		[[nodiscard]] std::span<const std::byte> values() const noexcept;

		void clear() noexcept;
	};

	/**
	 * Barrier: combines the shards' partial values, clears the writers.
	 */
	[[nodiscard]] CombinedSet combineShards(
		ref<const MessageTable> table_,
		const std::span<AccumulatorWriter> shards_,
		ref<const MoveMap> moved_
	);

	/**
	 * Folds each combined value into its field; drops count in staleSubject / unanswered, folds in `folded`.
	 */
	void foldCombined(
		ref<const MessageTable> table_,
		ref<const CombinedSet> set_,
		const ComponentResolver resolve_,
		const FnRef<void(Target subject_, ComponentTag component_)> touched_,
		ref<ApplyCounters> counters_
	);

	/** What one shard owns during a stage. */
	struct SendShard {
		RecordWriter records;
		ref<AccumulatorWriter> accumulators;
	};
}
