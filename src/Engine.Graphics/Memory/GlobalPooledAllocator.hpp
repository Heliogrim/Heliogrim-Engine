#pragma once

#include <Engine.Common/Sal.hpp>

#include "__fwd.hpp"
#include "Allocator.hpp"
#include "MemoryCache.hpp"
#include "../API/__vkFwd.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics::memory {
	class GlobalPooledAllocator final :
		public Allocator {
	public:
		using this_type = GlobalPooledAllocator;

	public:
		GlobalPooledAllocator(cref<sptr<Allocator>> nativeAllocator_);

		~GlobalPooledAllocator() override;

	public:
		void tidy();

	private:
		sptr<Allocator> _alloc;

	private:
		/* Guards `_cache`; one allocator per device is shared by all threads. */
		concurrent::SpinMutex _mtx;
		MemoryCache _cache;

	private:
		/**
		 * Query whether the given layout and size should be pooled or pool allocated
		 *
		 * @author Julius
		 * @date 29.07.2022
		 *
		 * @returns A bool.
		 */
		[[nodiscard]] bool shouldPool(cref<MemoryLayout> layout_, const u64 size_) const noexcept;

		[[nodiscard]] u64 nextPoolSize(const ptr<const MemoryPool> pool_, const u64 requestedSize_) const noexcept;

		[[nodiscard]] AllocationResult augmentPool(_Inout_ const ptr<MemoryPool> pool_, const u64 size_);

	public:
		[[nodiscard]] AllocationResult allocate(
			cref<MemoryLayout> layout_,
			const u64 size_,
			_Out_ ref<uptr<AllocatedMemory>> dst_
		) override;

		void free(mref<uptr<AllocatedMemory>> mem_) override;
	};
}

// TODO: Move to any vulkan helper layer
namespace vk {
	class Buffer;
	class Image;
}

namespace hg::engine::graphics {
	class Buffer;
	class Device;
}

namespace hg::engine::graphics::memory {
	[[nodiscard]] AllocationResult allocate(
		_In_ ref<GlobalPooledAllocator> alloc_,
		cref<sptr<Device>> device_,
		cref<MemoryProperties> props_,
		_Inout_ ref<Buffer> buffer_
	);

	[[nodiscard]] AllocationResult allocate(
		_In_ ref<GlobalPooledAllocator> alloc_,
		cref<sptr<Device>> device_,
		cref<vk::Buffer> buffer_,
		cref<MemoryProperties> props_,
		ref<uptr<AllocatedMemory>> dst_
	);

	[[nodiscard]] AllocationResult allocate(
		_In_ ref<GlobalPooledAllocator> alloc_,
		cref<sptr<Device>> device_,
		vk::Image image_,
		cref<MemoryProperties> props_,
		ref<uptr<AllocatedMemory>> dst_
	);
}
