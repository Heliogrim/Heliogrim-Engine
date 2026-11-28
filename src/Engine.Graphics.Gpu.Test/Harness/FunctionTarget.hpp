#pragma once

#include <Engine.Graphics/API/__vkFwd.hpp>

#include "Raster.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render.Command;
#endif

namespace hg::test::gpu {
	/** Records via the v2 path with `view_` as the only resolvable view, submits and waits idle. */
	void recordWithView(ref<const sptr<engine::graphics::Device>> device_, ref<engine::render::cmd::RenderCommandBuffer> cmd_, VkImageView view_);

	// A value no shading function under test writes; exactly representable
	inline constexpr static f32 sentinel = -4096.0F;

	/**
	 * @details Float render target the tests clear, draw into and read back; rests in `eColorAttachmentOptimal`.
	 */
	class FunctionTarget {
	public:
		FunctionTarget(ref<const sptr<engine::graphics::Device>> device_, const math::uivec2 extent_, const u32 layers_ = 1uL);

		FunctionTarget(ref<const FunctionTarget>) = delete;

		~FunctionTarget();

	public:
		ref<FunctionTarget> operator=(ref<const FunctionTarget>) = delete;

	private:
		sptr<engine::graphics::Device> _device;
		math::uivec2 _extent;
		u32 _layers;
		smr<engine::graphics::Texture> _texture;

	public:
		void clear(const math::fvec4 value_);

		// Reads one array layer
		[[nodiscard]] Raster read(const u32 layer_ = 0uL);

		[[nodiscard]] smr<engine::graphics::Texture> texture() const;

		[[nodiscard]] math::uivec2 extent() const;
	};
}
