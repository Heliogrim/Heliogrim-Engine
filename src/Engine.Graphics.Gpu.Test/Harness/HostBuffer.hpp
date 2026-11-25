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

		engine::graphics::Buffer buffer {};

		[[nodiscard]] std::span<u32> words() const;
	};
}
