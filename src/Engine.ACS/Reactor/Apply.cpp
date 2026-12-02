#include "Apply.hpp"

import std;
import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

ptr<void> hg::engine::acs::resolveOrCountDrop(
	ComponentResolver resolve_,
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
	std::span<const ptr<RecordHeader>> records_,
	ComponentResolver resolve_,
	FnRef<void(Target, ptr<const void>)> touched_,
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
