// Non-module TU: replaceable allocation functions attach to the global module.
#include <cstdlib>
#include <intrin.h>
#include <malloc.h>

import Engine.Common;
import Engine.Memory.Gate;
import Engine.Scheduler;
import std;

using namespace hg;

namespace {
	/** Read at namespace scope: a function-local static would guard-initialise inside the replaced operator new. */
	bool breakOnFirst = [] {
		const auto* env = std::getenv("HG_ALLOC_GATE_BREAK");
		return env != nullptr && env[0] == '1';
	}();
	std::atomic_flag broke {};

	void note(std::size_t size_) noexcept;

	[[nodiscard]] ptr<void> take(std::size_t size_) noexcept;

	[[nodiscard]] ptr<void> takeAligned(std::size_t size_, std::align_val_t align_) noexcept;

	[[nodiscard]] ptr<void> takeOrThrow(std::size_t size_);

	[[nodiscard]] ptr<void> takeAlignedOrThrow(std::size_t size_, std::align_val_t align_);

	void release(ptr<void> p_) noexcept;

	void releaseAligned(ptr<void> p_) noexcept;
}

void* operator new(const std::size_t size_) { return takeOrThrow(size_); }
void* operator new[](const std::size_t size_) { return takeOrThrow(size_); }
void* operator new(const std::size_t size_, const std::nothrow_t&) noexcept { return take(size_); }
void* operator new[](const std::size_t size_, const std::nothrow_t&) noexcept { return take(size_); }
void* operator new(const std::size_t size_, const std::align_val_t a_) { return takeAlignedOrThrow(size_, a_); }
void* operator new[](const std::size_t size_, const std::align_val_t a_) { return takeAlignedOrThrow(size_, a_); }
void* operator new(const std::size_t size_, const std::align_val_t a_, const std::nothrow_t&) noexcept { return takeAligned(size_, a_); }
void* operator new[](const std::size_t size_, const std::align_val_t a_, const std::nothrow_t&) noexcept { return takeAligned(size_, a_); }

void operator delete(void* p_) noexcept { release(p_); }
void operator delete[](void* p_) noexcept { release(p_); }
void operator delete(void* p_, std::size_t) noexcept { release(p_); }
void operator delete[](void* p_, std::size_t) noexcept { release(p_); }
void operator delete(void* p_, const std::nothrow_t&) noexcept { release(p_); }
void operator delete[](void* p_, const std::nothrow_t&) noexcept { release(p_); }
void operator delete(void* p_, std::align_val_t) noexcept { releaseAligned(p_); }
void operator delete[](void* p_, std::align_val_t) noexcept { releaseAligned(p_); }
void operator delete(void* p_, std::size_t, std::align_val_t) noexcept { releaseAligned(p_); }
void operator delete[](void* p_, std::size_t, std::align_val_t) noexcept { releaseAligned(p_); }
void operator delete(void* p_, std::align_val_t, const std::nothrow_t&) noexcept { releaseAligned(p_); }
void operator delete[](void* p_, std::align_val_t, const std::nothrow_t&) noexcept { releaseAligned(p_); }

/**/

namespace {
	void note(const std::size_t size_) noexcept {
		const auto watched = engine::scheduler::fiber::self::watching();

		if (watched && breakOnFirst && not broke.test_and_set(std::memory_order_relaxed)) {
			__debugbreak();
		}

		engine::memory::gate::record(size_, watched);
	}

	ptr<void> take(const std::size_t size_) noexcept {
		auto* p = std::malloc(size_ == 0uz ? 1uz : size_);

		if (p != nullptr) {
			note(size_);
		}

		return p;
	}

	ptr<void> takeAligned(const std::size_t size_, const std::align_val_t align_) noexcept {
		auto* p = _aligned_malloc(size_ == 0uz ? 1uz : size_, static_cast<std::size_t>(align_));

		if (p != nullptr) {
			note(size_);
		}

		return p;
	}

	ptr<void> takeOrThrow(const std::size_t size_) {
		if (auto* p = take(size_)) {
			return p;
		}

		throw std::bad_alloc {};
	}

	ptr<void> takeAlignedOrThrow(const std::size_t size_, const std::align_val_t align_) {
		if (auto* p = takeAligned(size_, align_)) {
			return p;
		}

		throw std::bad_alloc {};
	}

	void release(const ptr<void> p_) noexcept {
		if (p_ != nullptr) {
			engine::memory::gate::recordFree();
		}

		std::free(p_);
	}

	void releaseAligned(const ptr<void> p_) noexcept {
		if (p_ != nullptr) {
			engine::memory::gate::recordFree();
		}

		_aligned_free(p_);
	}
}
