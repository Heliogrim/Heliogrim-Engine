module;
module Engine.Observability;

import Engine.Common;
import Engine.Memory;
import std;

import :Counter;
import :MemoryCounters;

namespace {
	using hg::engine::memory::Tag;
	using hg::engine::memory::TagSnapshot;
	using hg::engine::obs::Gauge;
	using hg::u64;
	using hg::ref;

	/* One row per tag except eUntagged; adding a Tag fails the assert below until its row is added. */
	constexpr auto fieldCount = 9uz;
	static_assert(hg::engine::memory::tagCount == 3uz, "Add a gauge row for the new memory tag.");
	static_assert(sizeof(TagSnapshot) == fieldCount * sizeof(u64), "Add a gauge row for the new TagSnapshot field.");

	struct Row {
		Gauge<u64> gauge;
		u64 TagSnapshot::* field;
	};

	void publish(const Tag tag_, ref<std::array<Row, fieldCount>> gauges_) noexcept;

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

	constinit std::array<Row, fieldCount> audioGauges {
		Row { Gauge<u64> { "mem.audio.heldBytes" }, &TagSnapshot::heldBytes },
		Row { Gauge<u64> { "mem.audio.usedBytes" }, &TagSnapshot::usedBytes },
		Row { Gauge<u64> { "mem.audio.lastCycleUsedBytes" }, &TagSnapshot::lastCycleUsedBytes },
		Row { Gauge<u64> { "mem.audio.pages" }, &TagSnapshot::pages },
		Row { Gauge<u64> { "mem.audio.upstreamAllocs" }, &TagSnapshot::upstreamAllocs },
		Row { Gauge<u64> { "mem.audio.upstreamFrees" }, &TagSnapshot::upstreamFrees },
		Row { Gauge<u64> { "mem.audio.arenaResets" }, &TagSnapshot::arenaResets },
		Row { Gauge<u64> { "mem.audio.retainedBytes" }, &TagSnapshot::retainedBytes },
		Row { Gauge<u64> { "mem.audio.inPageWasteBytes" }, &TagSnapshot::inPageWasteBytes }
	};
}

void hg::engine::obs::publishMemoryCounters() noexcept {
	publish(memory::Tag::eRender, renderGauges);
	publish(memory::Tag::eAudio, audioGauges);
}

/**/

namespace {
	void publish(const Tag tag_, ref<std::array<Row, fieldCount>> gauges_) noexcept {
		const auto snap = hg::engine::memory::snapshot(tag_);
		for (auto& row : gauges_) {
			row.gauge.set(snap.*row.field);
		}
	}
}
