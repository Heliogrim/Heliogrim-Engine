module;

module Engine.ACS.Reactor;

import Engine.ACS;
import Engine.Common;
import std;

using namespace hg::engine::acs;
using namespace hg;

namespace {
	/** Each value starts 8-byte aligned. */
	[[nodiscard]] u32 slotSize(const u32 payload_) noexcept;
	/** Reserves an 8-byte aligned slot at the end; returns its offset. */
	/** Appends the value, or combines it into the one at the offset; returns the value's offset. */
	u32 append(ref<Vector<std::byte>> values_, const u32 size_);
}

u64 AccumulatorKeyHash::operator()(const AccumulatorKey& key_) const noexcept {
	auto hash = 14695981039346656037uLL;
	for (const auto part : {
		static_cast<u64>(key_.subject.handle.uid()),
		static_cast<u64>(key_.subject.handle.location().bits),
		(static_cast<u64>(key_.field) << 16uLL) | key_.component
	}) {
		hash = (hash ^ part) * 1099511628211uLL;
		hash ^= hash >> 29uLL;
	}
	return hash;
}

AccumulatorWriter::AccumulatorWriter(ref<const MessageTable> table_) :
	_table(std::addressof(table_)) {}

void AccumulatorWriter::add(
	ref<Sender> sender_,
	const Target subject_,
	const MessageId field_,
	const std::span<const std::byte> value_,
	const u16 component_
) {
	const auto& info = _table->info(field_);
	::hg::assertrt(info.kind == MessageKind::eAccumulator);
	::hg::assertrt(value_.size() == info.payloadSize);
	// Sum, Min and Max ignore the stamp; the counter still advances like RecordWriter::write.
	::hg::assertd(sender_.counter != ~0u);
	const auto counter = sender_.counter++;

	auto partial = value_;
	if (info.op == AccumulatorOp::eMaxBy || info.op == AccumulatorOp::eMinBy) {
		// uid only: stable across a domain move [51]
		const auto source = static_cast<u64>(sender_.source.handle.uid());
		_scratch.clear();
		_scratch.resize(info.partialSize);
		std::memcpy(_scratch.data(), value_.data(), value_.size());
		std::memcpy(_scratch.data() + info.partialSize - 16uz, std::addressof(source), sizeof(source));
		std::memcpy(_scratch.data() + info.partialSize - 8uz, std::addressof(counter), sizeof(counter));
		partial = _scratch;
	}

	const auto key = AccumulatorKey { subject_, field_, component_ };
	if (const auto it = _index.find(key); it != _index.end()) {
		info.combine(_values.data() + it->second, partial.data());
		return;
	}

	const auto offset = append(_values, info.partialSize);
	std::memcpy(_values.data() + offset, partial.data(), partial.size());
	_index.emplace(key, offset);
	_entries.push_back(Combined { key, offset });
}

u32 AccumulatorWriter::size() const noexcept {
	return static_cast<u32>(_entries.size());
}

std::span<const Combined> AccumulatorWriter::entries() const noexcept {
	return _entries;
}

std::span<const std::byte> AccumulatorWriter::values() const noexcept {
	return _values;
}

void AccumulatorWriter::clear() noexcept {
	_entries.clear();
	_values.clear();
	_index.clear();
}

CombinedSet hg::engine::acs::combineShards(
	ref<const MessageTable> table_,
	const std::span<AccumulatorWriter> shards_,
	ref<const MoveMap> moved_
) {
	auto set = CombinedSet {};
	auto index = DenseMap<AccumulatorKey, u32, AccumulatorKeyHash> {};

	for (auto& shard : shards_) {
		::hg::assertd(shard._table == std::addressof(table_));
		for (const auto& stored : shard.entries()) {
			auto entry = stored;
			entry.key.subject = rekeyed(entry.key.subject, moved_);
			const auto& info = table_.info(entry.key.field);
			const auto from = shard.values().data() + entry.valueOffset;
			if (const auto it = index.find(entry.key); it != index.end()) {
				info.combine(set.values.data() + it->second, from);
				continue;
			}

			const auto offset = append(set.values, info.partialSize);
			std::memcpy(set.values.data() + offset, from, info.partialSize);
			index.emplace(entry.key, offset);
			set.entries.push_back(Combined { entry.key, offset });
		}
		shard.clear();
	}

	std::ranges::sort(
		set.entries,
		[](const Combined& l_, const Combined& r_) {
			const auto& l = l_.key;
			const auto& r = r_.key;
			if (const auto c = l.subject.handle.location().bits <=> r.subject.handle.location().bits; c != 0) {
				return c < 0;
			}

			if (l.subject.handle.uid() != r.subject.handle.uid()) {
				return static_cast<u64>(l.subject.handle.uid()) < static_cast<u64>(r.subject.handle.uid());
			}

			if (l.field != r.field) {
				return static_cast<u16>(l.field) < static_cast<u16>(r.field);
			}

			return l.component < r.component;
		}
	);
	return set;
}

void hg::engine::acs::foldCombined(
	ref<const MessageTable> table_,
	ref<const CombinedSet> set_,
	const ComponentResolver resolve_,
	const FnRef<void(Target subject_, ComponentTag component_)> touched_,
	ref<ApplyCounters> counters_
) {
	for (const auto& entry : set_.entries) {
		const auto& info = table_.info(entry.key.field);
		::hg::assertrt(info.kind == MessageKind::eAccumulator);
		const auto component = resolveOrCountDrop(resolve_, entry.key.subject, info, entry.key.component, counters_);
		if (component == nullptr) {
			continue;
		}

		info.apply(component, set_.values.data() + entry.valueOffset);
		touched_(entry.key.subject, info.component);
		++counters_.folded;
	}
}

/**/

namespace {
	u32 slotSize(const u32 payload_) noexcept {
		return ::hg::engine::acs::detail::align_up(payload_, 8u);
	}

	u32 append(ref<Vector<std::byte>> values_, const u32 size_) {
		const auto offset = static_cast<u32>(values_.size());
		values_.resize(offset + slotSize(size_));
		return offset;
	}
}
