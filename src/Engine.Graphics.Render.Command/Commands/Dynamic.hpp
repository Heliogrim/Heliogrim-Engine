#pragma once

#include "Structs.hpp"
#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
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

	class DispatchIndirectRCmd final :
		public RenderCommand {
	public:
		constexpr DispatchIndirectRCmd(ref<const graphics::IndirectBufferView> view_) noexcept :
			view(view_) {}

	public:
		graphics::IndirectBufferView view;
	};

	class BeginRenderingRCmd final :
		public RenderCommand {
	public:
		BeginRenderingRCmd(mref<RenderingInfo> info_) noexcept :
			info(std::move(info_)) {}

	public:
		RenderingInfo info;
	};

	class EndRenderingRCmd final :
		public RenderCommand {
	public:
		constexpr EndRenderingRCmd() noexcept = default;
	};

	class BarrierRCmd final :
		public RenderCommand {
	public:
		BarrierRCmd(mref<BarrierInfo> barriers_) noexcept :
			barriers(std::move(barriers_)) {}

	public:
		BarrierInfo barriers;
	};
}
