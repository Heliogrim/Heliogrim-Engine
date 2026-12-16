module;
module Engine.Memory;

import std;
import Engine.Common;

import :Stats;
import :Tag;

using namespace hg::engine::memory;
using namespace hg;

namespace {
	std::array<TagStats, tagCount> table {};
}

ref<TagStats> engine::memory::stats(const Tag tag_) noexcept {
	return table[static_cast<std::size_t>(tag_)];
}

TagSnapshot engine::memory::snapshot(const Tag tag_) noexcept {
	const auto& s = stats(tag_);
	constexpr auto relaxed = std::memory_order_relaxed;
	return TagSnapshot {
		s.heldBytes.load(relaxed),
		s.usedBytes.load(relaxed),
		s.lastCycleUsedBytes.load(relaxed),
		s.pages.load(relaxed),
		s.upstreamAllocs.load(relaxed),
		s.upstreamFrees.load(relaxed),
		s.arenaResets.load(relaxed),
		s.retainedBytes.load(relaxed),
		s.inPageWasteBytes.load(relaxed)
	};
}
