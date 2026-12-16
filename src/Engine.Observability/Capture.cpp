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
import :TraceFile;
import :TraceRing;

using namespace hg::engine::obs;
using namespace hg::engine;
using namespace hg;

namespace hg::engine::obs {
	namespace {
		constexpr u32 poolSlots = 64u;
		constexpr u64 trackOffFiber = 0x8000'0000uLL;

		struct Block {
			ptr<TraceRing> rings = nullptr;
			ptr<u64> sequence = nullptr;
			u32 count = 0u;
			u32 records = 0u;
			ptr<Record> storage = nullptr;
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
		std::atomic<bool> running { false };
		/* steady_clock ticks at which the capture ends itself in `drainFrame`; 0 is open-ended. */
		std::atomic<std::chrono::steady_clock::rep> deadline { 0 };
		/* (epoch << 32) | sampleEveryFrames of the current capture; stored before `running`. */
		std::atomic<u64> sampling { 0uLL };
		ClockInfo clock {};
		/* Owned by whoever holds `draining`. */
		Opt<TraceWriter> writer {};
		concurrent::SpinMutex draining {};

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
		bool closeGate() noexcept;
		bool finalise() noexcept;

		u64 trackOf(const u32 ring_) noexcept;
		void emit(const u32 ring_, const RecordKind kind_, const u64 id_, const u64 payload_, const u64 track_) noexcept;
		void onSwitch(const scheduler::SwitchEvent event_, const ptr<scheduler::fiber::Fiber> fiber_) noexcept;
	}
}

void hg::engine::obs::initObservability(const u32 workers_, const u32 ringRecords_) {
	const auto count = workers_ + poolSlots;
	if (block.count < count || block.records < std::bit_ceil(ringRecords_)) {
		/* The old block is leaked on purpose, see the header comment. */
		const auto records = std::bit_ceil(std::max(ringRecords_, block.records));
		const auto slots = std::max(count, block.count);
		/* One allocation: [rings][sequences][records]; no tagged-allocation facility exists in the engine yet (ADR 0009). */
		const auto ringBytes = sizeof(TraceRing) * slots;
		const auto sequenceBytes = sizeof(u64) * slots;
		const auto recordsAt = (ringBytes + sequenceBytes + 63uz) & ~63uz;
		auto* const base = static_cast<ptr<std::byte>>(
			::operator new(recordsAt + sizeof(Record) * records * slots, std::align_val_t { 64uz })
		);
		auto* const rings = reinterpret_cast<ptr<TraceRing>>(base);
		auto* const sequence = reinterpret_cast<ptr<u64>>(base + ringBytes);
		auto* const storage = reinterpret_cast<ptr<Record>>(base + recordsAt);
		for (auto i = 0uz; i < slots; ++i) {
			new (rings + i) TraceRing { std::span<Record> { storage + i * records, records } };
			sequence[i] = 0uLL;
		}
		block = { rings, sequence, slots, records, storage };
	} else {
		/* Reused storage may hold records of the earlier run: empty every ring and restart the sequences. */
		for (auto i = 0uz; i < block.count; ++i) {
			new (block.rings + i) TraceRing { std::span<Record> { block.storage + i * block.records, block.records } };
			block.sequence[i] = 0uLL;
		}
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
	try {
		if (const auto stopped = stopCapture(); not stopped.has_value()) {
			Logger::warn(diag::render(stopped.error()));
		}
	} catch (...) {}
	initialised = false;
}

Result<void, diag::Diagnostic> hg::engine::obs::startCapture(ref<const CaptureOptions> options_) {
	if (not initialised) {
		return diag::Diagnostic::error(codes::obs("not-initialised"), "startCapture called before initObservability");
	}

	if (running.load(std::memory_order_relaxed)) {
		return diag::Diagnostic::error(codes::obs("already-capturing"), "startCapture called while a capture runs");
	}

	clock = calibrate(hasInvariantTsc());
	if (not options_.file.empty()) {
		auto opened = TraceWriter::open(options_.file, clock);
		if (not opened.has_value()) {
			return Unexpected { std::move(opened).error() };
		}

		concurrent::SpinLock guard { draining };
		writer.emplace(std::move(opened).value());
	}
	scheduler::traceSwitchHook.store(&onSwitch, std::memory_order_relaxed);
	deadline.store(
		options_.duration.count() > 0 ? (std::chrono::steady_clock::now() + options_.duration).time_since_epoch().count() : 0,
		std::memory_order_relaxed
	);
	const auto epoch = ++epochCounter != 0u ? epochCounter : ++epochCounter;
	sampling.store((static_cast<u64>(epoch) << 32uLL) | options_.sampleEveryFrames, std::memory_order_seq_cst);
	running.store(true, std::memory_order_seq_cst);
	if (options_.sampleEveryFrames == 0u) {
		captureEpoch.store(epoch, std::memory_order_release);
	}
	return {};
}

Result<void, diag::Diagnostic> hg::engine::obs::stopCapture() {
	closeGate();

	/* A frame drain in flight (possibly ending a timed capture) finishes first; later ones find `running` false and skip. */
	while (draining.test_and_set(std::memory_order_acquire)) {
		std::this_thread::yield();
	}
	const auto failed = finalise();
	draining.clear(std::memory_order_release);
	if (failed) {
		return diag::Diagnostic::error(codes::obs("trace-write-failed"), "the trace file could not be written");
	}

	return {};
}

void hg::engine::obs::drainFrame() noexcept {
	// `SpinLock::try_lock` can throw, so take the flag directly
	if (draining.test_and_set(std::memory_order_acquire)) {
		return;
	}

	try {
		if (running.load(std::memory_order_acquire)) {
			const auto due = deadline.load(std::memory_order_relaxed);
			if (due != 0 && std::chrono::steady_clock::now().time_since_epoch().count() >= due) {
				/* A timed capture ends here, under the drain flag; a write failure is reported now, nobody stops it later. */
				closeGate();
				if (finalise()) {
					Logger::warn(diag::render(diag::Diagnostic::error(codes::obs("trace-write-failed"), "the trace file could not be written")));
				}
			} else if (writer.has_value()) {
				writer->drainOnce();
			}
		}
	} catch (...) {
		/* A failed stream is sticky and reported by `stopCapture`. */
	}
	draining.clear(std::memory_order_release);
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

bool hg::engine::obs::captureRunning() noexcept {
	return running.load(std::memory_order_acquire);
}

void hg::engine::obs::sampleGate(const u64 frameIndex_) noexcept {
	const auto packed = sampling.load(std::memory_order_seq_cst);
	const auto every = static_cast<u32>(packed);
	const auto epoch = static_cast<u32>(packed >> 32uLL);
	if (every == 0u) {
		return;
	}

	u32 expected = 0u;
	if (frameIndex_ % every != 0uLL) {
		expected = epoch;
		captureEpoch.compare_exchange_strong(expected, 0u, std::memory_order_seq_cst);
		return;
	}

	if (captureEpoch.compare_exchange_strong(expected, epoch, std::memory_order_seq_cst)
		&& (not running.load(std::memory_order_seq_cst) || sampling.load(std::memory_order_seq_cst) != packed)) {
		expected = epoch;
		captureEpoch.compare_exchange_strong(expected, 0u, std::memory_order_seq_cst);
	}
}

void hg::engine::obs::traceEmit(const RecordKind kind_, const u64 id_, const u64 payload_) noexcept {
	const auto ring = ringOfThread();
	if (ring != noRing) {
		emit(ring, kind_, id_, payload_, trackOf(ring));
	}
}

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

u64 hg::engine::obs::emitSpan(const RecordKind kind_, const u64 id_, const u64 payload_) noexcept {
	const auto ring = ringOfThread();
	if (ring == noRing) {
		return 0uLL;
	}

	// ids are (ring << 48) | sequence; the sequence starts at 1 so a token is never 0
	const auto id = id_ != 0uLL ? id_ : (static_cast<u64>(ring) << 48uLL) | ++block.sequence[ring];
	emit(ring, kind_, id, payload_, trackOf(ring));
	return id;
}

/**/

namespace hg::engine::obs {
	namespace {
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
			static_assert(static_cast<u64>(scheduler::SwitchEvent::eSuspendDone) - 1uLL == suspendDonePayload);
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

		bool closeGate() noexcept {
			const auto wasRunning = running.exchange(false, std::memory_order_seq_cst);
			/* seq_cst pair with `sampleGate`'s arm-then-recheck: a racing arm is either undone there or ordered before this store. */
			captureEpoch.store(0u, std::memory_order_seq_cst);
			scheduler::traceSwitchHook.store(nullptr, std::memory_order_relaxed);
			return wasRunning;
		}

		/* Caller holds `draining`. Drains once more, writes the End chunk and closes the file; true if the writer failed. */
		bool finalise() noexcept {
			bool failed = false;
			if (writer.has_value()) {
				try {
					writer->drainOnce();
					writer->finish(now(), ringlessThreads());
				} catch (...) {
					failed = true;
				}
				failed = failed || writer->failed();
				try {
					writer.reset();
				} catch (...) {}
			}
			return failed;
		}
	}
}
