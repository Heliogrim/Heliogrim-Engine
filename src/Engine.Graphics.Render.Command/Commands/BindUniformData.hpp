#pragma once

#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Accel.Lang;
import Engine.Common;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.Types;
import std;
#endif

namespace hg::engine::render::cmd {
	/** Serves uniform and storage elements (`RenderCommandBuffer::bindData`). The `size` bytes live right behind the command in the same arena allocation (`allocateCommandExtra`). */
	class BindUniformDataRCmd final :
		public RenderCommand {
	public:
		constexpr static u32 maxSize = 4096u;

		BindUniformDataRCmd(const StringView id_, const u32 size_) noexcept :
			id(id_),
			size(size_) {}

	public:
		/* the interface id; a literal or a string the CompiledGraph owns, as the command outlives the pass body */
		StringView id;
		u32 size;

		[[nodiscard]] ptr<std::byte> data() noexcept {
			return reinterpret_cast<ptr<std::byte>>(this + 1);
		}

		[[nodiscard]] std::span<const std::byte> bytes() const noexcept {
			return { reinterpret_cast<ptr<const std::byte>>(this + 1), size };
		}
	};
}
