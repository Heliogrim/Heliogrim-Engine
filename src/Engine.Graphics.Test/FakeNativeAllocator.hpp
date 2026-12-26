#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import std;
#endif

namespace hg::test {
	using namespace hg::engine::graphics;
	using namespace hg::engine::graphics::memory;

	class FakeNativeAllocator final :
		public Allocator {
	public:
		std::atomic<u64> _next { 0x1000uLL };
		std::atomic<s64> _live { 0 };
		std::atomic<s64> _budget { (std::numeric_limits<s64>::max)() };
		std::atomic<u64> _maxSize { (std::numeric_limits<u64>::max)() };
		std::atomic<u64> _lastSize { 0uLL };

	public:
		[[nodiscard]] AllocationResult allocate(cref<MemoryLayout> layout_, const u64 size_, ref<uptr<AllocatedMemory>> dst_) override {
			_lastSize.store(size_, std::memory_order_relaxed);
			if (size_ > _maxSize.load(std::memory_order_relaxed) || _budget.fetch_sub(1, std::memory_order_relaxed) <= 0) {
				return AllocationResult::eOutOfMemory;
			}

			const auto handle = _next.fetch_add(1uLL, std::memory_order_relaxed);
			dst_ = make_uptr<AllocatedMemory>(
				this,
				nullptr,
				layout_,
				size_,
				0uLL,
				nullptr,
				reinterpret_cast<decltype(AllocatedMemory::vkMemory)>(handle)
			);
			_live.fetch_add(1, std::memory_order_relaxed);
			return AllocationResult::eSuccess;
		}

		void free(mref<uptr<AllocatedMemory>> mem_) override {
			mem_->vkMemory = nullptr;
			mem_.reset();
			_live.fetch_sub(1, std::memory_order_relaxed);
		}
	};
}
