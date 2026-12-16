module;

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <Engine.Common/__macro.hpp>
#include <Windows.h>
#endif

module Engine.Memory;

import std;
import Engine.Common;
import Engine.Asserts;

import :PagePool;
import :Stats;
import :Tag;

using namespace hg::engine::memory;
using namespace hg;

namespace {
	ptr<PageHeader> upstream(const Tag tag_, const u64 pages_);

	void downstream(const Tag tag_, ptr<PageHeader> span_) noexcept;

	bool lowMemory() noexcept;

	ptr<PageHeader> detach(ref<ptr<PageHeader>> list_, ref<u64> freePages_, const u64 count_) noexcept;
}

PagePool::PagePool(const Tag tag_, ref<const RetentionSettings> settings_) :
	_tag(tag_),
	_settings(settings_) {}

PagePool::~PagePool() {
	assertd(outstandingPages() == 0uLL);

	while (_free != nullptr) {
		const auto next = _free->next;
		downstream(_tag, _free);
		_free = next;
	}
}

ptr<PageHeader> PagePool::acquire() {
	{
		concurrent::SpinLock lock { _mtx };
		if (_free != nullptr) {
			auto* page = _free;
			_free = page->next;
			page->next = nullptr;
			--_freePages;
			_cyclePeak = std::max(_cyclePeak, _heldPages - _freePages);
			return page;
		}

		++_heldPages;
		_cyclePeak = std::max(_cyclePeak, _heldPages - _freePages);
	}

	return upstream(_tag, 1uLL);
}

void PagePool::release(ptr<PageHeader> page_) noexcept {
	assertd(page_->pages == 1u);
	concurrent::SpinLock lock { _mtx };
	page_->next = _free;
	_free = page_;
	++_freePages;
}

ptr<PageHeader> PagePool::acquireLarge(const u64 bytes_) {
	if (bytes_ > std::numeric_limits<u32>::max() * pageSize - sizeof(PageHeader)) {
		::hg::panic("Engine.Memory: large span exceeds the page header range.");
	}

	const auto pages = (bytes_ + sizeof(PageHeader) + pageSize - 1uLL) / pageSize;
	// Spans are tracked in TagStats only, never in heldPages().
	return upstream(_tag, pages);
}

void PagePool::releaseLarge(ptr<PageHeader> span_) noexcept {
	downstream(_tag, span_);
}

u64 PagePool::heldPages() const noexcept {
	concurrent::SpinLock lock { _mtx };
	return _heldPages;
}

u64 PagePool::outstandingPages() const noexcept {
	concurrent::SpinLock lock { _mtx };
	return _heldPages - _freePages;
}

Tag PagePool::tag() const noexcept {
	return _tag;
}

void PagePool::endCycle() noexcept {
	ptr<PageHeader> dead = nullptr;
	{
		concurrent::SpinLock lock { _mtx };
		const auto outstanding = _heldPages - _freePages;
		const auto baseline = [this] { return static_cast<u64>((_baselineQ8 + 255LL) >> 8); };

		const auto spike = _cyclePeak > baseline();
		_baselineQ8 += ((static_cast<s64>(_cyclePeak) << 8) - _baselineQ8) >> _settings.smoothingShift;

		if (spike) {
			_graceLeft = _settings.grace;
		} else if (_burst) {
			// hint active: no release
		} else if (_graceLeft > 0uL) {
			--_graceLeft;
		} else {
			const auto floor = std::max(baseline(), outstanding);
			if (_heldPages > floor) {
				const auto excess = _heldPages - floor;
				const auto want = std::max(1uLL, static_cast<u64>(std::ceil(static_cast<float>(excess) * _settings.decay)));
				const auto count = std::min(want, excess);
				dead = detach(_free, _freePages, count);
				_heldPages -= count;
			}
		}

		_cyclePeak = outstanding;

		auto& s = stats(_tag);
		s.retainedBytes.store(_freePages * pageSize, std::memory_order_relaxed);
		s.lastCycleUsedBytes.store(s.usedBytes.load(std::memory_order_relaxed), std::memory_order_relaxed);
		s.usedBytes.store(0uLL, std::memory_order_relaxed);
		s.inPageWasteBytes.store(0uLL, std::memory_order_relaxed);
	}

	while (dead != nullptr) {
		const auto next = dead->next;
		downstream(_tag, dead);
		dead = next;
	}

	if (lowMemory()) {
		trimToBaseline();
	}
}

void PagePool::expectBurst() noexcept {
	concurrent::SpinLock lock { _mtx };
	_burst = true;
}

void PagePool::settled() noexcept {
	{
		concurrent::SpinLock lock { _mtx };
		_burst = false;
	}
	trimToBaseline();
}

void PagePool::trimToBaseline() noexcept {
	ptr<PageHeader> dead = nullptr;
	{
		concurrent::SpinLock lock { _mtx };
		const auto outstanding = _heldPages - _freePages;
		const auto floor = std::max(static_cast<u64>((_baselineQ8 + 255LL) >> 8), outstanding);
		if (_heldPages > floor) {
			const auto count = _heldPages - floor;
			dead = detach(_free, _freePages, count);
			_heldPages -= count;
		}
		stats(_tag).retainedBytes.store(_freePages * pageSize, std::memory_order_relaxed);
	}

	while (dead != nullptr) {
		const auto next = dead->next;
		downstream(_tag, dead);
		dead = next;
	}
}

u64 PagePool::baselinePages() const noexcept {
	concurrent::SpinLock lock { _mtx };
	return static_cast<u64>((_baselineQ8 + 255LL) >> 8);
}

/**/

namespace {
	ptr<PageHeader> upstream(const Tag tag_, const u64 pages_) {
		const auto bytes = pages_ * PagePool::pageSize;
		auto* mem = ::operator new(bytes, std::align_val_t { PagePool::pageSize }, std::nothrow);
		if (mem == nullptr) {
			::hg::panic("Engine.Memory: upstream page allocation failed.");
		}

		auto& s = stats(tag_);
		s.heldBytes.fetch_add(bytes, std::memory_order_relaxed);
		s.pages.fetch_add(pages_, std::memory_order_relaxed);
		s.upstreamAllocs.fetch_add(1uLL, std::memory_order_relaxed);

		return new (mem) PageHeader { nullptr, static_cast<u32>(pages_), 0u };
	}

	void downstream(const Tag tag_, ptr<PageHeader> span_) noexcept {
		const auto pages = static_cast<u64>(span_->pages);
		const auto bytes = pages * PagePool::pageSize;
		::operator delete(span_, std::align_val_t { PagePool::pageSize });

		auto& s = stats(tag_);
		s.heldBytes.fetch_sub(bytes, std::memory_order_relaxed);
		s.pages.fetch_sub(pages, std::memory_order_relaxed);
		s.upstreamFrees.fetch_add(1uLL, std::memory_order_relaxed);
	}

	bool lowMemory() noexcept {
#if defined(_WIN32)
		static const HANDLE handle = ::CreateMemoryResourceNotification(LowMemoryResourceNotification);
		auto state = BOOL { FALSE };
		return handle != nullptr && ::QueryMemoryResourceNotification(handle, &state) != FALSE && state != FALSE;
#else
		return false;
#endif
	}

	/** Detaches up to `count_` pages from the free list; the caller frees them outside the lock. */
	ptr<PageHeader> detach(ref<ptr<PageHeader>> list_, ref<u64> freePages_, const u64 count_) noexcept {
		ptr<PageHeader> out = nullptr;
		for (auto i = 0uLL; i < count_ && list_ != nullptr; ++i) {
			auto* page = list_;
			list_ = page->next;
			page->next = out;
			out = page;
			--freePages_;
		}
		return out;
	}
}
