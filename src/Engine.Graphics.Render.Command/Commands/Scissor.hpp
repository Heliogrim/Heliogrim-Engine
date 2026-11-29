#pragma once

#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::cmd {
	/** Replaces the scissor `beginRendering` set from its area; inside beginRendering only. */
	class ScissorRCmd final :
		public RenderCommand {
	public:
		explicit ScissorRCmd(const vk::Rect2D rect_) noexcept :
			rect(rect_) {}

	public:
		vk::Rect2D rect;
	};
}
