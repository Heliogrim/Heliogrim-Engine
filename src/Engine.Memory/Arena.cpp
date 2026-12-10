module;
module Engine.Memory;

import std;
import Engine.Common;
import Engine.Asserts;

import :Arena;
import :PagePool;
import :Stats;
import :Tag;

using namespace hg::engine::memory;
using namespace hg;

ArenaCore::ArenaCore(ref<PagePool> pool_) noexcept :
	_pool(pool_) {}

ArenaCore::~ArenaCore() noexcept = default;

ptr<PageHeader> ArenaCore::takePage() {
	{
		concurrent::SpinLock lock { _mtx };
		++_outstanding;
		if (_cache != nullptr) {
			auto* page = _cache;
			_cache = page->next;
			page->next = nullptr;
			return page;
		}
	}
	return _pool.acquire();
}

void ArenaCore::returnPages(ptr<PageHeader> first_) noexcept {
	concurrent::SpinLock lock { _mtx };
	while (first_ != nullptr) {
		auto* next = first_->next;
		first_->next = _cache;
		_cache = first_;
		--_outstanding;
		first_ = next;
	}
}

ptr<PageHeader> ArenaCore::takeLarge(const u64 bytes_) {
	// shortcut: large spans always hit upstream (counted by the gate), when a steady-state user appears add a span cache.
	auto* span = _pool.acquireLarge(bytes_);
	concurrent::SpinLock lock { _mtx };
	span->next = _large;
	_large = span;
	return span;
}

void ArenaCore::reset() noexcept {
	concurrent::SpinLock lock { _mtx };

	while (_shared != nullptr) {
		auto* next = _shared->next;
		_shared->next = _cache;
		_cache = _shared;
		--_outstanding;
		_shared = next;
	}
	_cursor = 0uz;
	_end = 0uz;

	assertd(_outstanding == 0uLL);
	if (_bumps.load(std::memory_order_relaxed) != 0uLL) {
		::hg::panic("Engine.Memory: arena reset while a bump is still open.");
	}

	auto* cache = std::exchange(_cache, nullptr);
	auto* large = std::exchange(_large, nullptr);
	lock.unlock();

	while (cache != nullptr) {
		auto* next = cache->next;
		_pool.release(cache);
		cache = next;
	}
	while (large != nullptr) {
		auto* next = large->next;
		_pool.releaseLarge(large);
		large = next;
	}

	stats(_pool.tag()).arenaResets.fetch_add(1uLL, std::memory_order_relaxed);
}

void ArenaCore::openBump() noexcept {
	_bumps.fetch_add(1uLL, std::memory_order_relaxed);
}

void ArenaCore::closeBump() noexcept {
	_bumps.fetch_sub(1uLL, std::memory_order_relaxed);
}

ptr<void> ArenaCore::allocate(const std::size_t size_, const std::size_t align_) {
	if (size_ + align_ > PagePool::payload) {
		auto* span = takeLarge(size_ + align_);
		const auto at = reinterpret_cast<std::uintptr_t>(span) + sizeof(PageHeader);
		return reinterpret_cast<ptr<void>>((at + align_ - 1uz) & ~(align_ - 1uz));
	}

	auto* fresh = static_cast<ptr<PageHeader>>(nullptr);
	{
		concurrent::SpinLock lock { _mtx };
		const auto p = (_cursor + align_ - 1uz) & ~(align_ - 1uz);
		if (p + size_ <= _end) {
			_cursor = p + size_;
			return reinterpret_cast<ptr<void>>(p);
		}
	}

	fresh = _pool.acquire();
	concurrent::SpinLock lock { _mtx };
	++_outstanding;
	fresh->next = _shared;
	_shared = fresh;
	const auto base = reinterpret_cast<std::uintptr_t>(fresh);
	_end = base + PagePool::pageSize;
	const auto p = (base + sizeof(PageHeader) + align_ - 1uz) & ~(align_ - 1uz);
	_cursor = p + size_;
	return reinterpret_cast<ptr<void>>(p);
}

Tag ArenaCore::tag() const noexcept {
	return _pool.tag();
}
