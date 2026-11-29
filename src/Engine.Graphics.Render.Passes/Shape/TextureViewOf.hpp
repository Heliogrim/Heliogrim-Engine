#pragma once

#include <Engine.Graphics/vkinc.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import std;
#endif

namespace hg::engine::render::graph {
	/** The raw `VkImageView` of a texture-like object as `u64`, built on first use; the check and the build are serialised. */
	[[nodiscard]] u64 viewOf(const nmpt<graphics::TextureLikeObject> image_);
}
