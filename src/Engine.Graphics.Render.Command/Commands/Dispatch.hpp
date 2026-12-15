#pragma once

#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::cmd {
	class DispatchRCmd final :
		public RenderCommand {
	public:
		constexpr DispatchRCmd(const u32 x_, const u32 y_, const u32 z_) noexcept :
			x(x_),
			y(y_),
			z(z_) {}

	public:
		u32 x;
		u32 y;
		u32 z;
	};
}
