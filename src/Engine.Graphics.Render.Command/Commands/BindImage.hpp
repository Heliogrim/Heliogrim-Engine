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
	/** Binds a view of a graph image under the interface id; resolved by the executor, not by the pass body. */
	class BindImageRCmd final :
		public RenderCommand {
	public:
		BindImageRCmd(const StringView id_, const graph::ResourceView view_) noexcept :
			id(id_),
			view(view_) {}

	public:
		/* the interface id; a literal or a string the CompiledGraph owns, as the command outlives the pass body */
		StringView id;
		graph::ResourceView view;
	};
}
