module;
module Engine.Memory;

import std;
import Engine.Common;
import Engine.Asserts;

import :Arena;
import :Bump;
import :PagePool;
import :Stats;

using namespace hg::engine::memory;
using namespace hg;

ptr<void> BumpCore::refill(const std::size_t size_, const std::size_t align_) {
	assertd(_arena != nullptr);

	if (not _live) {
		_arena->openBump();
		_live = true;
	}

	if (size_ + align_ > PagePool::payload) {
		auto* span = _arena->takeLarge(size_ + align_);
		_usedTotal += size_;
		stats(_arena->tag()).usedBytes.fetch_add(size_, std::memory_order_relaxed);

		const auto at = reinterpret_cast<std::uintptr_t>(span) + sizeof(PageHeader);
		return reinterpret_cast<ptr<void>>((at + align_ - 1uz) & ~(align_ - 1uz));
	}

	closePage();

	auto* page = _arena->takePage();
	page->next = _pages;
	_pages = page;
	_pageStart = reinterpret_cast<std::uintptr_t>(page) + sizeof(PageHeader);
	_cursor = _pageStart;
	_end = reinterpret_cast<std::uintptr_t>(page) + PagePool::pageSize;

	return allocate(size_, align_);
}

void BumpCore::release() noexcept {
	if (_arena == nullptr) {
		return;
	}

	closePage();
	if (_pages != nullptr) {
		_arena->returnPages(_pages);
	}
	if (_live) {
		_arena->closeBump();
		_live = false;
	}
	_pages = nullptr;
	_pageStart = _cursor = _end = 0uz;
}

u64 BumpCore::usedBytes() const noexcept {
	return _usedTotal + static_cast<u64>(_cursor - _pageStart);
}

void BumpCore::closePage() noexcept {
	if (_pages == nullptr) {
		return;
	}

	const auto used = static_cast<u64>(_cursor - _pageStart);
	auto& s = stats(_arena->tag());
	s.usedBytes.fetch_add(used, std::memory_order_relaxed);
	s.inPageWasteBytes.fetch_add(static_cast<u64>(_end - _cursor), std::memory_order_relaxed);
	_usedTotal += used;
	_pageStart = _cursor = _end;
}

