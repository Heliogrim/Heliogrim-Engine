module;

module Engine.ACS.Reactor;

import Engine.ACS;
import Engine.Common;
import std;

using namespace hg::engine::acs;
using namespace hg;

ptr<void> hg::engine::acs::resolveOrCountDrop(
	const ComponentResolver resolve_,
	const Target subject_,
	ref<const MessageInfo> info_,
	const u16 component_,
	ref<ApplyCounters> counters_
) {
	const auto resolved = resolve_(subject_, info_, component_);

	::hg::assertd(resolved.alive || resolved.component == nullptr);
	if (not resolved.alive) {
		++counters_.staleSubject;
		return nullptr;
	}

	if (resolved.component == nullptr) {
		++counters_.unanswered;
		return nullptr;
	}

	return resolved.component;
}

void hg::engine::acs::applyRecords(
	ref<const MessageTable> table_,
	const std::span<const ptr<RecordHeader>> records_,
	const ComponentResolver resolve_,
	const FnRef<void(Target subject_, ComponentTag component_)> touched_,
	ref<ApplyCounters> counters_
) {
	for (const auto header : records_) {
		const auto& info = table_.info(header->message);
		::hg::assertrt(info.kind == MessageKind::eApplied);
		const auto component = resolveOrCountDrop(resolve_, header->subject, info, header->component, counters_);
		if (component == nullptr) {
			continue;
		}

		info.apply(component, reinterpret_cast<ptr<const std::byte>>(header) + sizeof(RecordHeader));
		touched_(header->subject, info.component);
		++counters_.applied;
	}
}

hg::engine::acs::BarrierResult hg::engine::acs::runApplyBarrier(
	ref<const MessageTable> table_,
	ref<ShardBuffers<std::byte>> records_,
	const std::span<AccumulatorWriter> accumulators_,
	ref<const MoveMap> moved_,
	const ComponentResolver resolve_,
	const FnRef<void(Target subject_, ComponentTag component_)> touched_
) {
	auto result = BarrierResult {};

	const auto combined = combineShards(table_, accumulators_, moved_);
	foldCombined(table_, combined, resolve_, touched_, result.counters);

	records_.drain(
		[&](const std::span<const std::span<std::byte>> shards_) {
			result.bucketed = bucket(table_, shards_, moved_);
			applyRecords(table_, result.bucketed.applied, resolve_, touched_, result.counters);
		}
	);

	result.bucketed.applied.clear();
	result.bucketed.domains.clear();
	return result;
}
