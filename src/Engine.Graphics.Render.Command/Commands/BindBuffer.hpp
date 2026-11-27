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
	class BindBufferRCmd final :
		public RenderCommand {
	public:
		BindBufferRCmd(const accel::lang::SymbolId symbolId_, const graph::ResourceHandle buffer_, const u64 offset_, const u64 size_) noexcept :
			symbolId(symbolId_),
			buffer(buffer_),
			offset(offset_),
			size(size_) {}

		accel::lang::SymbolId symbolId;
		graph::ResourceHandle buffer;
		u64 offset;
		u64 size;
	};
}
