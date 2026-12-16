module;
module Engine.Observability;

import std;
import Engine.Common;
import Engine.Memory;

import :Counter;
import :MemoryCounters;

namespace {
	using hg::engine::memory::TagSnapshot;
	using hg::engine::obs::Gauge;
	using hg::u64;

	/* One row per tag except eUntagged; adding a Tag fails the assert below until its row is added. */
	constexpr auto fieldCount = 9uz;
	static_assert(hg::engine::memory::tagCount == 2uz, "Add a gauge row for the new memory tag.");
	static_assert(sizeof(TagSnapshot) == fieldCount * sizeof(u64), "Add a gauge row for the new TagSnapshot field.");

	struct Row {
		Gauge<u64> gauge;
		u64 TagSnapshot::* field;
	};

	constinit std::array<Row, fieldCount> renderGauges {
		Row { Gauge<u64> { "mem.render.heldBytes" }, &TagSnapshot::heldBytes },
		Row { Gauge<u64> { "mem.render.usedBytes" }, &TagSnapshot::usedBytes },
		Row { Gauge<u64> { "mem.render.lastCycleUsedBytes" }, &TagSnapshot::lastCycleUsedBytes },
		Row { Gauge<u64> { "mem.render.pages" }, &TagSnapshot::pages },
		Row { Gauge<u64> { "mem.render.upstreamAllocs" }, &TagSnapshot::upstreamAllocs },
		Row { Gauge<u64> { "mem.render.upstreamFrees" }, &TagSnapshot::upstreamFrees },
		Row { Gauge<u64> { "mem.render.arenaResets" }, &TagSnapshot::arenaResets },
		Row { Gauge<u64> { "mem.render.retainedBytes" }, &TagSnapshot::retainedBytes },
		Row { Gauge<u64> { "mem.render.inPageWasteBytes" }, &TagSnapshot::inPageWasteBytes }
	};
}

void hg::engine::obs::publishMemoryCounters() noexcept {
	const auto snap = memory::snapshot(memory::Tag::eRender);
	for (auto& row : renderGauges) {
		row.gauge.set(snap.*row.field);
	}
}
