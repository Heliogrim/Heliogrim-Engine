#include "Apply.hpp"

import std;
import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

void hg::engine::acs::applyRecords(
	ref<const MessageTable> table_,
	std::span<const ptr<RecordHeader>> records_,
	ComponentResolver resolve_,
	FnRef<void(Target, ptr<const void>)> touched_,
	ref<ApplyCounters> counters_
) {
	for (const auto header : records_) {
		const auto& info = table_.info(header->message);
		::hg::assertrt(info.kind == MessageKind::eApplied);
		const auto resolved = resolve_(header->subject, info, header->component);

		::hg::assertd(resolved.alive || resolved.component == nullptr);
		if (not resolved.alive) {
			++counters_.staleSubject;
			continue;
		}
		if (resolved.component == nullptr) {
			++counters_.unanswered;
			continue;
		}

		info.apply(resolved.component, reinterpret_cast<ptr<const std::byte>>(header) + sizeof(RecordHeader));
		touched_(header->subject, info.component);
		++counters_.applied;
	}
}
