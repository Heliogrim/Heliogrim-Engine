#pragma once

#include <Engine.Graphics/vkinc.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph.Device;
import std;
#endif

namespace hg::engine::render::graph {
	/** A 1x1 RGBA8 image cleared to one colour, in shader-read layout; the view stands in for a missing texture. */
	class FallbackImage {
	public:
		FallbackImage(sptr<graphics::Device> device_, const vk::ClearColorValue color_);

		FallbackImage(ref<const FallbackImage>) = delete;

		~FallbackImage();

	private:
		sptr<graphics::Device> _device;

		DeviceBlockSource _blocks;
		DeviceSizeQuery _sizes;

		TargetExtent _target {};
		Opt<DeviceBlock> _block {};
		DeviceResource _resource {};

		uptr<ViewCache> _views {};
		u64 _view = 0uLL;

	public:
		/** The raw `VkImageView`. */
		[[nodiscard]] u64 view() const noexcept {
			return _view;
		}

	public:
		/** The image, for readback. */
		[[nodiscard]] vk::Image image() const noexcept {
			return _resource.image;
		}
	};
}
