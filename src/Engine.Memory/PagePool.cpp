module;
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
}

PagePool::PagePool(const Tag tag_) :
	_tag(tag_) {}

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
			return page;
		}

		++_heldPages;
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
