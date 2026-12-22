#pragma once

#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
#endif

namespace hg::engine::render::cmd {
	/** Fills [offset, offset + size) of a buffer with a repeated u32. */
	class FillBufferRCmd final :
		public RenderCommand {
	public:
		FillBufferRCmd(const graph::ResourceHandle dst_, const u64 offset_, const u64 size_, const u32 value_) noexcept :
			dst(dst_),
			offset(offset_),
			size(size_),
			value(value_) {}

	public:
		graph::ResourceHandle dst;
		u64 offset;
		u64 size;
		u32 value;
	};
}
