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
	/** The `size` bytes live right behind the command in the same arena allocation (`allocateCommandExtra`). */
	class BindUniformDataRCmd final :
		public RenderCommand {
	public:
		constexpr static u32 maxSize = 4096u;

		BindUniformDataRCmd(const accel::lang::SymbolId symbolId_, const u32 size_) noexcept :
			symbolId(symbolId_),
			size(size_) {}

		accel::lang::SymbolId symbolId;
		u32 size;

		[[nodiscard]] std::byte* data() noexcept {
			return reinterpret_cast<std::byte*>(this + 1);
		}

		[[nodiscard]] std::span<const std::byte> bytes() const noexcept {
			return { reinterpret_cast<const std::byte*>(this + 1), size };
		}
	};
}
