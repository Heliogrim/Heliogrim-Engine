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
	/** Image to buffer, tightly packed. */
	class CopyRCmd final :
		public RenderCommand {
	public:
		CopyRCmd(
			const graph::ResourceView src_,
			const graph::ResourceHandle dst_,
			const u32 width_,
			const u32 height_,
			const u32 depth_
		) noexcept :
			src(src_),
			dst(dst_),
			width(width_),
			height(height_),
			depth(depth_) {}

	public:
		graph::ResourceView src;
		graph::ResourceHandle dst;
		/* extent of the copied mip: the resolver only knows handles */
		u32 width;
		u32 height;
		u32 depth;
	};

	/** Buffer to buffer from offset 0. */
	class CopyBufferRCmd final :
		public RenderCommand {
	public:
		CopyBufferRCmd(const graph::ResourceHandle src_, const graph::ResourceHandle dst_, const u64 bytes_) noexcept :
			src(src_),
			dst(dst_),
			bytes(bytes_) {}

	public:
		graph::ResourceHandle src;
		graph::ResourceHandle dst;
		u64 bytes;
	};
}
