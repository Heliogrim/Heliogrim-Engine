#pragma once

#include <Engine.Graphics/vkinc.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import std;
#endif

namespace hg::engine::render::graph {
	/** One run of UI triangles under one scissor and one image; `imageView` 0 samples `UiInputs::defaultImage`. */
	struct UiDraw {
		u32 firstIndex = 0uL;
		u32 indexCount = 0uL;
		vk::Rect2D scissor {};
		u64 imageView = 0uLL;
	};

	/** The captured UI of one frame: opaque and alpha draws share one vertex and one index buffer, positions in target pixels. */
	struct UiInputs {
		nmpt<const graphics::VertexBufferView> vertices = nullptr;
		nmpt<const graphics::IndexBufferView> indices = nullptr;
		Vector<UiDraw> opaque {};
		Vector<UiDraw> alpha {};
		/** The raw `VkImageView` sampled by an untextured draw. */
		u64 defaultImage = 0uLL;
	};
}
