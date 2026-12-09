module;
module Engine.Observability;

import std;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Logging;
import Engine.Scheduler;

import :Capture;
import :Clock;
import :Codes;
import :Record;
import :Span;
import :TraceRing;

using namespace hg::engine::obs;
using namespace hg::engine;
using namespace hg;

namespace hg::engine::obs { namespace {
	constexpr u32 poolSlots = 64u;
	constexpr u64 trackOffFiber = 0x8000'0000uLL;

	struct Block {
		TraceRing* rings = nullptr;
		u64* sequence = nullptr;
		u32 count = 0u;
		u32 records = 0u;
	};

	/* Written by init before any recording thread binds; read-only afterwards. */
	Block block {};
	bool initialised = false;

	std::atomic<u32> generation { 1u };
	/* Dense ring slots, claimed lazily per thread; released slots wait in `freeSlots` (reserved at init, so pushes never allocate). */
	std::atomic<u32> nextSlot { 0u };
	u32 slotLimit = 0u;
	std::atomic_flag slotLock {};
	Vector<u32> freeSlots {};
	std::atomic<u64> ringless { 0u };
	std::atomic<bool> ringlessReported { false };
	u32 epochCounter = 0u;
	ClockInfo clock {};

	/* Read only inside traceBegin, traceEnd and the switch hook. */
	struct Binding {
		u32 generation = 0u;
		u32 ring = noRing;
		/* Set when the thread is exiting; nothing is recorded afterwards, so the slot is free for reuse. */
		bool retired = false;
	};

	thread_local Binding binding {};

	/* Returns the thread's slot on exit. */
	struct SlotGuard {
		~SlotGuard() noexcept;
	};

	u32 claimSlot() noexcept;

	u64 trackOf(const u32 ring_) noexcept {
		const auto* const fiber = scheduler::fiber::self::current();
		return fiber != nullptr ? fiber->traceTrack : (trackOffFiber | ring_);
	}

	void emit(const u32 ring_, const RecordKind kind_, const u64 id_, const u64 payload_, const u64 track_) noexcept {
		const Record record { now(), id_, payload_, static_cast<u32>(track_), kind_ };
		block.rings[ring_].push(record);
	}

	void onSwitch(const scheduler::SwitchEvent event_, const ptr<scheduler::fiber::Fiber> fiber_) noexcept {
		const auto ring = ringOfThread();
		if (ring == noRing) {
			return;
		}
		/* Runs on the switching thread, so the record lands in the ring of the worker doing the switch. */
		const auto resume = event_ == scheduler::SwitchEvent::eResume;
		const auto payload = resume ? static_cast<u64>(ring) : static_cast<u64>(event_) - 1uLL;
		emit(ring, resume ? RecordKind::eResume : RecordKind::eSuspend, 0uLL, payload, fiber_->traceTrack);
	}

	SlotGuard::~SlotGuard() noexcept {
		const auto ring = binding.ring;
		binding.retired = true;
		binding.ring = noRing;
		if (ring == noRing || binding.generation != generation.load(std::memory_order_acquire)) {
			return;
		}
		while (slotLock.test_and_set(std::memory_order_acquire)) {
			std::this_thread::yield();
		}
		freeSlots.push_back(ring);
		slotLock.clear(std::memory_order_release);
	}

	u32 claimSlot() noexcept {
		while (slotLock.test_and_set(std::memory_order_acquire)) {
			std::this_thread::yield();
		}
		auto slot = noRing;
		if (not freeSlots.empty()) {
			slot = freeSlots.back();
			freeSlots.pop_back();
		}
		slotLock.clear(std::memory_order_release);

		if (slot == noRing) {
			const auto next = nextSlot.fetch_add(1u, std::memory_order_relaxed);
			slot = next < slotLimit ? next : noRing;
		}
		return slot;
	}
} }

u32 hg::engine::obs::ringOfThread() noexcept {
	if (binding.retired) {
		return noRing;
	}
	const auto gen = generation.load(std::memory_order_acquire);
	if (binding.generation != gen) {
		binding.generation = gen;
		binding.ring = claimSlot();
		if (binding.ring != noRing) {
			/* Constructing the guard registers the release for the thread's exit. */
			thread_local const SlotGuard guard {};
			(void)guard;
		} else {
			ringless.fetch_add(1u, std::memory_order_relaxed);
			if (not ringlessReported.exchange(true, std::memory_order_relaxed)) {
				const auto& info = codes::obs("ring-pool-exhausted");
				const diag::Diagnostic warning = diag::Diagnostic::warning(info, "all ring slots are taken");
				Logger::warn(diag::render(warning));
			}
		}
	}
	return binding.ring;
}

void hg::engine::obs::initObservability(const u32 workers_, const u32 ringRecords_) {
	const auto count = workers_ + poolSlots;
	if (block.count < count) {
		/* The old block is leaked on purpose, see the header comment. */
		const auto records = std::bit_ceil(std::max(ringRecords_, block.records));
		/* One allocation: [rings][sequences][records]; no tagged-allocation facility exists in the engine yet (ADR 0009). */
		const auto ringBytes = sizeof(TraceRing) * count;
		const auto sequenceBytes = sizeof(u64) * count;
		const auto recordsAt = (ringBytes + sequenceBytes + 63uz) & ~63uz;
		auto* const base = static_cast<std::byte*>(
			::operator new(recordsAt + sizeof(Record) * records * count, std::align_val_t { 64uz })
		);
		auto* const rings = reinterpret_cast<TraceRing*>(base);
		auto* const sequence = reinterpret_cast<u64*>(base + ringBytes);
		auto* const storage = reinterpret_cast<Record*>(base + recordsAt);
		for (auto i = 0uz; i < count; ++i) {
			new (rings + i) TraceRing { std::span<Record> { storage + i * records, records } };
			sequence[i] = 0uLL;
		}
		block = { rings, sequence, count, records };
	}

	slotLimit = count;
	freeSlots.clear();
	freeSlots.reserve(count);
	ringless.store(0uLL, std::memory_order_relaxed);
	nextSlot.store(0u, std::memory_order_relaxed);
	ringlessReported.store(false, std::memory_order_relaxed);
	generation.fetch_add(1u, std::memory_order_release);
	initialised = true;
}

void hg::engine::obs::shutdownObservability() noexcept {
	stopCapture();
	initialised = false;
}

Result<void, diag::Diagnostic> hg::engine::obs::startCapture() {
	if (not initialised) {
		return diag::Diagnostic::error(codes::obs("not-initialised"), "startCapture called before initObservability");
	}
	if (captureEpoch.load(std::memory_order_relaxed) != 0u) {
		return diag::Diagnostic::error(codes::obs("already-capturing"), "startCapture called while a capture runs");
	}

	clock = calibrate(hasInvariantTsc());
	scheduler::traceSwitchHook.store(&onSwitch, std::memory_order_relaxed);
	captureEpoch.store(++epochCounter != 0u ? epochCounter : ++epochCounter, std::memory_order_release);
	return {};
}

void hg::engine::obs::stopCapture() noexcept {
	captureEpoch.store(0u, std::memory_order_release);
	scheduler::traceSwitchHook.store(nullptr, std::memory_order_relaxed);
}

ClockInfo hg::engine::obs::captureClock() noexcept {
	return clock;
}

u64 hg::engine::obs::ringlessThreads() noexcept {
	return ringless.load(std::memory_order_relaxed);
}

std::span<TraceRing> hg::engine::obs::rings() noexcept {
	return { block.rings, block.count };
}

u64 hg::engine::obs::nextSpanId(const u32 ring_) noexcept {
	// ids are (ring << 48) | sequence; the sequence starts at 1 so a token is never 0
	return (static_cast<u64>(ring_) << 48uLL) | ++block.sequence[ring_];
}

void hg::engine::obs::emitOnTrack(const u32 ring_, const RecordKind kind_, const u64 id_, const u64 payload_) noexcept {
	emit(ring_, kind_, id_, payload_, trackOf(ring_));
}
