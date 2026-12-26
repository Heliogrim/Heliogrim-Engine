module;
module Engine.Memory.Gate;

import Engine.Common;
import std;

using namespace hg::engine::memory::gate;
using namespace hg;

namespace {
	constexpr auto relaxed = std::memory_order_relaxed;

	std::atomic<u64> watchedAllocs { 0uLL };
	std::atomic<u64> watchedBytes { 0uLL };
	std::atomic<u64> totalAllocs { 0uLL };
	std::atomic<u64> totalFrees { 0uLL };

	thread_local Counts local {};
}

Counts engine::memory::gate::global() noexcept {
	return Counts { watchedAllocs.load(relaxed), watchedBytes.load(relaxed), totalAllocs.load(relaxed), totalFrees.load(relaxed) };
}

Counts engine::memory::gate::thisThread() noexcept {
	return local;
}

void engine::memory::gate::resetCounts() noexcept {
	watchedAllocs.store(0uLL, relaxed);
	watchedBytes.store(0uLL, relaxed);
	totalAllocs.store(0uLL, relaxed);
	totalFrees.store(0uLL, relaxed);

	local = Counts {};
}

void engine::memory::gate::record(const u64 bytes_, const bool watched_) noexcept {
	totalAllocs.fetch_add(1uLL, relaxed);
	++local.totalAllocs;

	if (watched_) {
		watchedAllocs.fetch_add(1uLL, relaxed);
		watchedBytes.fetch_add(bytes_, relaxed);
		++local.watchedAllocs;
		local.watchedBytes += bytes_;
	}
}

void engine::memory::gate::recordFree() noexcept {
	totalFrees.fetch_add(1uLL, relaxed);
	++local.totalFrees;
}
