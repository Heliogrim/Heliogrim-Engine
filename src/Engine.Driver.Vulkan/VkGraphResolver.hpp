#pragma once

#include <Engine.Graphics/API/__vkFwd.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
#endif

namespace hg::driver::vk {
	/**
	 * @details What the translator resolves graph handles with. Const and thread-safe; every method throws `std::runtime_error` when the handle is not backed.
	 */
	class VkGraphResolver {
	public:
		using this_type = VkGraphResolver;

	public:
		virtual ~VkGraphResolver() noexcept = default;

	public:
		[[nodiscard]] virtual VkImage image(const engine::render::graph::ResourceHandle handle_) const = 0;

		[[nodiscard]] virtual VkImageView view(ref<const engine::render::graph::ResourceView> view_) const = 0;

		[[nodiscard]] virtual VkBuffer buffer(const engine::render::graph::ResourceHandle handle_) const = 0;

		/** Format of a graph image; undefined when the backing is unknown. */
		[[nodiscard]] virtual ::vk::Format format(const engine::render::graph::ResourceHandle) const {
			return ::vk::Format {};
		}

		/** Extent of mip 0 of a graph image; zero when the backing is unknown. */
		[[nodiscard]] virtual ::vk::Extent3D extent(const engine::render::graph::ResourceHandle) const {
			return ::vk::Extent3D {};
		}

		/** Byte size of a graph buffer, 0 when the backing is unknown. */
		[[nodiscard]] virtual u64 bufferSize(const engine::render::graph::ResourceHandle) const {
			return 0uLL;
		}
	};
}
