#include "RenderTargetKey.hpp"

import Engine.Common;

using namespace hg::engine::render;
using namespace hg;

/**/

namespace {
	constinit std::atomic_uint32_t nextTargetKey { 1uL };
}

/**/

RenderTargetKey hg::engine::render::generate_render_target_key() {
	return RenderTargetKey { nextTargetKey.fetch_add(1uL, std::memory_order::relaxed) };
}
