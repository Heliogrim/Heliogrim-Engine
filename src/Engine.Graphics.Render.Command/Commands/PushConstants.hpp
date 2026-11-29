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
	/** Same trailing storage as `BindUniformDataRCmd`. */
	class PushConstantsRCmd final :
		public RenderCommand {
	public:
		PushConstantsRCmd(const u32 offset_, const u32 size_) noexcept :
			offset(offset_),
			size(size_) {}

	public:
		u32 offset;
		u32 size;

		[[nodiscard]] ptr<std::byte> data() noexcept {
			return reinterpret_cast<ptr<std::byte>>(this + 1);
		}

		[[nodiscard]] std::span<const std::byte> bytes() const noexcept {
			return { reinterpret_cast<ptr<const std::byte>>(this + 1), size };
		}
	};
}
