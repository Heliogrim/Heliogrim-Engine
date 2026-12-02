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
		Target subject;
		MessageId field;
		u16 component;

		[[nodiscard]] bool operator==(const AccumulatorKey&) const noexcept = default;
	};

	struct AccumulatorKeyHash {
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
	public:
		explicit AccumulatorWriter(ref<const MessageTable> table_);

		void add(
			ref<Sender> sender_,
			const Target subject_,
			MessageId field_,
			std::span<const std::byte> value_,
			u16 component_ = 0u
		);

		/** Distinct (subject, field, component) triples. */
		[[nodiscard]] u32 size() const noexcept;

	private:
		friend CombinedSet combineShards(ref<const MessageTable>, std::span<AccumulatorWriter>);

		[[nodiscard]] std::span<const Combined> entries() const noexcept;

		[[nodiscard]] std::span<const std::byte> values() const noexcept;

		void clear() noexcept;

		ptr<const MessageTable> _table;
		Vector<Combined> _entries;
		Vector<std::byte> _values;
		DenseMap<AccumulatorKey, u32, AccumulatorKeyHash> _index;
		/** Partial of the value being added, for MaxBy and MinBy. */
		Vector<std::byte> _scratch;
	};

	/**
	 * Barrier: combines the shards' partial values, clears the writers.
	 */
	[[nodiscard]] CombinedSet combineShards(ref<const MessageTable> table_, std::span<AccumulatorWriter> shards_);

	/**
	 * Folds each combined value into its field; drops count in staleSubject / unanswered, folds in `folded`.
	 */
	void foldCombined(
		ref<const MessageTable> table_,
		ref<const CombinedSet> set_,
		const ComponentResolver resolve_,
		FnRef<void(Target, ptr<const void>)> touched_,
		ref<ApplyCounters> counters_
	);

	/** What one shard owns during a stage. */
	struct SendShard {
		RecordWriter records;
		ref<AccumulatorWriter> accumulators;
	};
}
