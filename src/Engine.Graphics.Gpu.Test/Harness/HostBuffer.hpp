#pragma once

#include <Engine.Graphics/API/__vkFwd.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
#endif

namespace hg::test::gpu {
	/**
	 * @details Host visible, coherent and persistently mapped buffer for raw command tests; destroys itself.
	 */
	struct HostBuffer {
		HostBuffer(ref<const sptr<engine::graphics::Device>> device_, const u64 size_, const VkBufferUsageFlags usage_);

		HostBuffer(ref<const HostBuffer>) = delete;

		~HostBuffer();

		ref<HostBuffer> operator=(ref<const HostBuffer>) = delete;

	private:
		/* own device memory: pooled suballocations share one, which cannot be mapped twice */
		engine::graphics::memory::VkAllocator _dedicated;

	public:
		engine::graphics::Buffer buffer {};

	public:
		[[nodiscard]] std::span<u32> words() const;
	};
}
