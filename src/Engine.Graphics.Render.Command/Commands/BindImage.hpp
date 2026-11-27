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
	/** Binds a view of a graph image under the symbol; resolved by the executor, not by the pass body. */
	class BindImageRCmd final :
		public RenderCommand {
	public:
		BindImageRCmd(const accel::lang::SymbolId symbolId_, const graph::ResourceView view_) noexcept :
			symbolId(symbolId_),
			view(view_) {}

		accel::lang::SymbolId symbolId;
		graph::ResourceView view;
	};
}
