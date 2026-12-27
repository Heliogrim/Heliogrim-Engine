#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::render::graph {
	/**
	 * A vertex-stage inbound bound from the vertex buffer at `location` with byte `offset` into the vertex;
	 * `format` is a `vk::Format`, -1 derives it from the shader type.
	 */
	struct VertexInput {
		String id;
		u32 location;
		u32 offset;
		s32 format = -1L;
	};
}
