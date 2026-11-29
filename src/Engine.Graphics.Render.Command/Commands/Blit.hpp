#pragma once

#include "../RenderCommand.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::cmd {
	/** Image to image, whole mip 0 of each, linear filter; `src` in TransferSrc, `dst` in TransferDst. */
	class BlitRCmd final :
		public RenderCommand {
	public:
		BlitRCmd(const graph::ResourceView src_, const graph::ResourceView dst_) noexcept :
			src(src_),
			dst(dst_) {}

	public:
		graph::ResourceView src;
		graph::ResourceView dst;
	};
}
