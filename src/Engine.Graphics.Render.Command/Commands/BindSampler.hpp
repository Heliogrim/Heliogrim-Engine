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
	class BindSamplerRCmd final :
		public RenderCommand {
	public:
		BindSamplerRCmd(const accel::lang::SymbolId symbolId_, ref<const graphics::SamplerDesc> desc_) noexcept :
			symbolId(symbolId_),
			desc(desc_) {}

		accel::lang::SymbolId symbolId;
		graphics::SamplerDesc desc;
	};
}
