#pragma once

#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
#endif

namespace hg::engine::render::cmd {
	class DispatchIndirectRCmd final :
		public RenderCommand {
	public:
		constexpr DispatchIndirectRCmd(ref<const graphics::IndirectBufferView> view_) noexcept :
			view(view_) {}

	public:
		graphics::IndirectBufferView view;
	};
}
