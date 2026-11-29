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
		BindSamplerRCmd(const StringView id_, ref<const graphics::SamplerDesc> desc_) noexcept :
			id(id_),
			desc(desc_) {}

	public:
		/* the interface id; a literal or a string the CompiledGraph owns, as the command outlives the pass body */
		StringView id;
		graphics::SamplerDesc desc;
	};
}
