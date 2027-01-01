module;

module Engine.ACS.Reactor;

import Engine.ACS;
import Engine.Common;
import std;

using namespace hg::engine::acs;
using namespace hg;

namespace {
	struct SortEntry {
		ptr<RecordHeader> header;
		ptr<const std::byte> payload;
	};

	[[nodiscard]] std::strong_ordering compareRecords(ref<const SortEntry> l_, ref<const SortEntry> r_, const bool consumed_);

	[[nodiscard]] bool sameSubject(ref<const Target> l_, ref<const Target> r_) noexcept;
}

Bucketed hg::engine::acs::bucket(
	ref<const MessageTable> table_,
	const std::span<const std::span<std::byte>> shardBytes_,
	ref<const MoveMap> moved_
) {
	auto applied = Vector<SortEntry> {};
	auto consumed = Vector<std::pair<u16, SortEntry>> {};

	for (const auto& shard : shardBytes_) {
		forEachRecord(
			shard,
			[&](ref<RecordHeader> header_, const std::span<std::byte> payload_) {
				header_.subject = rekeyed(header_.subject, moved_);
				const auto entry = SortEntry { &header_, payload_.data() };
				const auto& info = table_.info(header_.message);
				switch (info.kind) {
					case MessageKind::eApplied:
						::hg::assertrt(header_.size == info.payloadSize);
						applied.push_back(entry);
						break;
					case MessageKind::eConsumed:
						::hg::assertrt(header_.size == info.payloadSize);
						consumed.emplace_back(static_cast<u16>(header_.message), entry);
						break;
					case MessageKind::eAccumulator:
						// accumulator values travel through AccumulatorWriter, never records; ignored here
						break;
				}
			}
		);
	}

	/**/

	auto result = Bucketed {};

	std::ranges::sort(
		applied,
		[](const SortEntry& l_, const SortEntry& r_) { return compareRecords(l_, r_, false) < 0; }
	);
	result.applied.reserve(applied.size());
	for (auto i = 0uz; i < applied.size(); ++i) {
		const auto domain = applied[i].header->subject.handle.domain();
		if (result.domains.empty() || result.domains.back().domain != domain) {
			result.domains.push_back(DomainRange { domain, static_cast<u32>(i), 0u });
		}
		++result.domains.back().count;
		result.applied.push_back(applied[i].header);
	}

	/**/

	std::ranges::sort(
		consumed,
		[](const auto& l_, const auto& r_) {
			return l_.first != r_.first ? l_.first < r_.first : compareRecords(l_.second, r_.second, true) < 0;
		}
	);
	for (const auto& [message, entry] : consumed) {
		if (result.consumed.empty() || static_cast<u16>(result.consumed.back().message) != message) {
			result.consumed.push_back(ConsumedRuns { .message = MessageId { message } });
		}
		auto& runs = result.consumed.back();
		const auto size = entry.header->size;
		const auto index = static_cast<u32>(runs.components.size());

		runs.payloads.insert(runs.payloads.end(), entry.payload, entry.payload + size);
		runs.components.push_back(entry.header->component);
		if (runs.runs.empty() || not sameSubject(runs.runs.back().subject, entry.header->subject)) {
			runs.runs.push_back(SubjectRun { entry.header->subject, index, 0u });
		}
		++runs.runs.back().count;
	}

	return result;
}

Vector<DomainRange> hg::engine::acs::cutBySubject(const std::span<const ptr<RecordHeader>> records_, const u32 maxRecords_) {
	auto chunks = Vector<DomainRange> {};
	if (records_.empty()) {
		return chunks;
	}

	const auto domain = records_.front()->subject.handle.domain();
	::hg::assertd(records_.back()->subject.handle.domain() == domain);
	auto first = 0u;
	auto count = 0u;
	auto i = 0uz;
	while (i < records_.size()) {
		auto end = i;
		while (end < records_.size() && sameSubject(records_[end]->subject, records_[i]->subject)) {
			++end;
		}
		const auto run = static_cast<u32>(end - i);

		if (count > 0u && count + run > maxRecords_) {
			chunks.push_back(DomainRange { domain, first, count });
			first += count;
			count = 0u;
		}
		count += run;
		i = end;
	}
	chunks.push_back(DomainRange { domain, first, count });
	return chunks;
}

/**/

namespace {
	[[nodiscard]] std::strong_ordering compareRecords(ref<const SortEntry> l_, ref<const SortEntry> r_, const bool consumed_) {
		const auto& l = *l_.header;
		const auto& r = *r_.header;
		const auto& lh = l.subject.handle;
		const auto& rh = r.subject.handle;

		if (auto c = lh.location().bits <=> rh.location().bits; c != 0) {
			return c;
		}

		if (auto c = static_cast<u64>(lh.uid()) <=> static_cast<u64>(rh.uid()); c != 0) {
			return c;
		}

		if (auto c = l.key <=> r.key; c != 0) {
			return c;
		}

		// uid only: stable across a domain move [51]
		if (auto c = static_cast<u64>(l.source.handle.uid()) <=> static_cast<u64>(r.source.handle.uid()); c != 0) {
			return c;
		}

		if (auto c = l.counter <=> r.counter; c != 0) {
			return c;
		}

		// applied: one sequence across methods; consumed: one message per inbox, so the component separates
		if (auto c = (consumed_ ? l.component : static_cast<u16>(l.message)) <=>
				(consumed_ ? r.component : static_cast<u16>(r.message));
			c != 0) {
			return c;
		}

		if (l.size != r.size) {
			return l.size <=> r.size;
		}

		const auto bytes = std::memcmp(l_.payload, r_.payload, l.size);
		return bytes <=> 0;
	}

	[[nodiscard]] bool sameSubject(ref<const Target> l_, ref<const Target> r_) noexcept {
		return l_ == r_;
	}
}
