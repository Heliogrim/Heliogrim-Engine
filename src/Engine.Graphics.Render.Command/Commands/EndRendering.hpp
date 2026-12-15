#pragma once

#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::cmd {
	class EndRenderingRCmd final :
		public RenderCommand {
	public:
		constexpr EndRenderingRCmd() noexcept = default;
	};
}
