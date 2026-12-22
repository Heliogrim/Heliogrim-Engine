#pragma once

#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
#endif

namespace hg::engine::render::cmd {
	class DrawIndexedIndirectCountRCmd final :
		public RenderCommand {
	public:
		constexpr explicit DrawIndexedIndirectCountRCmd(ref<const graphics::IndirectCountView> view_) noexcept :
			RenderCommand(),
			view(view_) {}

	public:
		const graphics::IndirectCountView view;
	};

	class DrawDispatchIndirectRCmd :
		public RenderCommand {
	public:
		using this_type = DrawDispatchIndirectRCmd;

	public:
		constexpr DrawDispatchIndirectRCmd(
			ref<const graphics::IndirectBufferView> view_,
			const bool indexedPrimitive_
		) noexcept :
			view(view_),
			indexedPrimitive(indexedPrimitive_) {}

		constexpr ~DrawDispatchIndirectRCmd() noexcept = default;

	public:
		const graphics::IndirectBufferView view;
		const bool indexedPrimitive;
	};
}
