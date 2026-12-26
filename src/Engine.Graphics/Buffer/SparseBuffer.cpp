#include "SparseBuffer.hpp"

#include "SparseBufferView.hpp"
#include "../vkinc.hpp"
#include "../Command/CommandQueue.hpp"
#include "../Memory/VirtualMemory.hpp"

// TODO: Remove

import Engine.Asserts;
import Engine.Async;
import Engine.Common;
import Engine.Core;
import Engine.Graphics.Core;

using namespace hg::engine::graphics;
using namespace hg;

SparseBuffer::SparseBuffer() noexcept :
	_bufferSize(0uLL),
	_memory(nullptr),
	_pages(),
	_vkBuffer(nullptr),
	_vkBufferUsageFlags(),
	_changed(false) {}

SparseBuffer::SparseBuffer(
	mref<uptr<VirtualMemory>> memory_,
	u64 bufferSize_,
	cref<vk::Buffer> buffer_,
	cref<vk::BufferUsageFlags> usageFlags_
) noexcept :
	_bufferSize(bufferSize_),
	_memory(std::move(memory_)),
	_pages(),
	_vkBuffer(buffer_),
	_vkBufferUsageFlags(usageFlags_),
	_changed(false) {}

SparseBuffer::SparseBuffer(mref<this_type> other_) noexcept :
	InheritMeta(std::move(other_)),
	_bufferSize(std::exchange(other_._bufferSize, 0uLL)),
	_memory(std::move(other_._memory)),
	_pages(std::move(other_._pages)),
	_vkBuffer(std::exchange(other_._vkBuffer, nullptr)),
	_vkBufferUsageFlags(std::exchange(other_._vkBufferUsageFlags, {})),
	_changed(std::exchange(other_._changed, false)),
	_bindings(std::move(other_._bindings)) {}

SparseBuffer::~SparseBuffer() {
	tidy();
}

ref<SparseBuffer::this_type> SparseBuffer::operator=(mref<this_type> other_) noexcept {
	if (std::addressof(other_) != this) {
		/**
		 * Might be equal to `std::swap(*this, other_)`
		 */

		_bufferSize = std::exchange(other_._bufferSize, _bufferSize);
		_memory.swap(other_._memory);
		std::swap(_pages, other_._pages);
		_vkBuffer = std::exchange(other_._vkBuffer, _vkBuffer);
		_vkBufferUsageFlags = std::exchange(other_._vkBufferUsageFlags, _vkBufferUsageFlags);
		_changed = std::exchange(other_._changed, _changed);
		_bindings = std::exchange(other_._bindings, _bindings);
		swapGeneration(other_);
	}

	return *this;
}

void SparseBuffer::tidy() {
	/**
	 * Destroy Buffer before backing memory or pages
	 */
	if (_vkBuffer) {
		// TODO: Check whether virtual buffer should get a reference to the device
		engine::Graphics::get()->getCurrentDevice()->vkDevice().destroyBuffer(_vkBuffer);
		_bufferSize = 0uLL;
	}

	/**
	 * Cleanup Pages
	 */
	for (auto& entry : _pages) {
		/* Memory Pages are getting freed by follow-up memory destructor */
		::hg::discard = entry->release();
		entry.reset();
	}

	_pages.clear();

	/**
	 * Cleanup Memory
	 */
	_memory.reset();
}

nmpt<const VirtualMemory> SparseBuffer::memory() const noexcept {
	return _memory.get();
}

nmpt<VirtualMemory> SparseBuffer::memory() noexcept {
	return _memory.get();
}

u64 SparseBuffer::size() const noexcept {
	return _bufferSize;
}

u64 SparseBuffer::memorySize() const noexcept {
	return _memory->size();
}

u64 SparseBuffer::memoryResidentialSize() const noexcept {
	return _memory->allocatedSize();
}

vk::Buffer SparseBuffer::vkBuffer() const noexcept {
	return _vkBuffer;
}

vk::BufferUsageFlags SparseBuffer::vkBufferUsageFlags() const noexcept {
	return _vkBufferUsageFlags;
}

nmpt<SparseBufferPage> SparseBuffer::addPage(const u64 size_, const u64 offset_) {
	#ifdef _DEBUG
	for (const auto& entry : _pages) {
		if (entry->resourceOffset() >= (offset_ + size_)) {
			continue;
		}

		const auto eo { entry->resourceOffset() };
		const auto es { entry->resourceSize() };

		assert((eo + es) <= offset_);
	}
	#endif

	// Warning: Replace virtual memory page offset
	const auto memPage = _memory->definePage(0uLL, size_);
	assert(memPage);

	auto page = make_uptr<SparseBufferPage>(
		memPage,
		size_,
		offset_
	);

	auto* const result = page.get();
	_pages.emplace_back(::hg::move(page));
	return result;
}

bool SparseBuffer::growPages(const u64 pageCount_) {
	const auto pageSize = _memory->layout().align;
	const auto firstPage = _pages.size();

	while (_pages.size() < pageCount_) {
		if (addPage(pageSize, _pages.size() * pageSize)->load()) {
			continue;
		}

		for (auto page = firstPage; page < _pages.size(); ++page) {
			_memory->undefinePage(_pages[page]->release());
		}
		_pages.resize(firstPage);
		return false;
	}

	return true;
}

u64 SparseBuffer::getPageCount() const noexcept {
	return _pages.size();
}

void SparseBuffer::assureTiledPages(const u64 offset_, const u64 size_) {}

void SparseBuffer::selectPages(
	const u64 offset_,
	const u64 size_,
	ref<Vector<nmpt<SparseBufferPage>>> pages_
) {
	const u64 lowerBound { offset_ };
	const u64 upperBound { offset_ + size_ };

	for (auto& entry : _pages) {
		const u64 pageUpperBound { entry->resourceOffset() + entry->resourceSize() };

		if (entry->resourceOffset() > upperBound || lowerBound > pageUpperBound) {
			continue;
		}

		pages_.emplace_back(entry.get());
	}
}

uptr<SparseBufferView> SparseBuffer::makeView(const u64 offset_, const u64 size_) {
	assureTiledPages(offset_, size_);

	auto pages = Vector<nmpt<SparseBufferPage>> {};
	selectPages(offset_, size_, pages);

	/**
	 * Take the time to sort the pages by it's mip level (virtual backing)
	 */
	std::ranges::sort(
		pages,
		[](nmpt<SparseBufferPage> left_, nmpt<SparseBufferPage> right_) {
			return left_->resourceOffset() < right_->resourceOffset();
		}
	);

	/**/

	return uptr<SparseBufferView>(
		new SparseBufferView(
			*this,
			::hg::move(pages),
			offset_,
			size_
		)
	);
}

void SparseBuffer::updateBindingData(const u64 firstPage_) {
	_bindings.clear();
	for (auto page = firstPage_; page < _pages.size(); ++page) {
		_bindings.emplace_back(_pages[page]->vkSparseMemoryBind());
	}
}

static vk::SparseBufferMemoryBindInfo makeBindData(VkBuffer buffer_, cref<Vector<vk::SparseMemoryBind>> bindings_) {
	return vk::SparseBufferMemoryBindInfo { buffer_, static_cast<u32>(bindings_.size()), bindings_.data() };
}

void SparseBuffer::enqueueBinding(const ptr<CommandQueue> queue_) {
	const auto bindData { makeBindData(_vkBuffer, _bindings) };
	vk::BindSparseInfo bsi {
		0,
		nullptr,
		_bindings.empty() ? 0uL : 1uL,
		&bindData,
		0,
		nullptr,
		0,
		nullptr,
		0,
		nullptr,
		nullptr
	};

	const auto res = withLock(queue_->submitMutex(), [&] { return queue_->vkQueue().bindSparse(1, &bsi, nullptr); });
	if (res != vk::Result::eSuccess) {
		::hg::panic("bindSparse failed: " + std::to_string(static_cast<VkResult>(res)));
	}
}

void SparseBuffer::enqueueBinding(
	const ptr<CommandQueue> queue_,
	cref<Vector<vk::Semaphore>> waits_,
	cref<Vector<vk::Semaphore>> signals_
) {
	const auto bindData { makeBindData(_vkBuffer, _bindings) };
	vk::BindSparseInfo bsi {
		static_cast<u32>(waits_.size()),
		waits_.data(),
		_bindings.empty() ? 0uL : 1uL,
		&bindData,
		0,
		nullptr,
		0,
		nullptr,
		static_cast<u32>(signals_.size()),
		signals_.data(),
		nullptr
	};

	const auto res = withLock(queue_->submitMutex(), [&] { return queue_->vkQueue().bindSparse(1, &bsi, nullptr); });
	if (res != vk::Result::eSuccess) {
		::hg::panic("bindSparse failed: " + std::to_string(static_cast<VkResult>(res)));
	}
}

void SparseBuffer::enqueueBindingSync(const ptr<CommandQueue> queue_) {
	const auto bindData { makeBindData(_vkBuffer, _bindings) };
	vk::BindSparseInfo bsi {
		0,
		nullptr,
		_bindings.empty() ? 0uL : 1uL,
		&bindData,
		0,
		nullptr,
		0,
		nullptr,
		0,
		nullptr,
		nullptr
	};

	auto fence { queue_->device()->vkDevice().createFence(vk::FenceCreateInfo {}) };

	// Vulkan external sync: the queue must not be used concurrently; the fence wait stays outside.
	auto res = withLock(queue_->submitMutex(), [&] { return queue_->vkQueue().bindSparse(1, &bsi, fence); });
	if (res != vk::Result::eSuccess) {
		::hg::panic("bindSparse failed: " + std::to_string(static_cast<VkResult>(res)));
	}

	res = queue_->device()->vkDevice().waitForFences(1uL, &fence, VK_TRUE, UINT64_MAX);
	queue_->device()->vkDevice().destroyFence(fence);
	if (res != vk::Result::eSuccess) {
		::hg::panic("waitForFences failed: " + std::to_string(static_cast<VkResult>(res)));
	}
}

ref<const Vector<vk::SparseMemoryBind>> SparseBuffer::bindings() const noexcept {
	return _bindings;
}
