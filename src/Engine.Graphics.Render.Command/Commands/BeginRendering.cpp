#include "BeginRendering.hpp"

#include "../RenderCommandAllocator.hpp"

using namespace hg::engine::render::cmd;
using namespace hg;

ptr<BeginRenderingRCmd> BeginRenderingRCmd::make(ref<RenderCommandAllocator> alloc_, ref<const RenderingInfo> info_) {
	auto* const cmd = alloc_.allocateCommandExtra<this_type>(info_.colors.size_bytes(), Key {}, info_).value();
	std::ranges::uninitialized_copy(info_.colors, std::span { cmd->data(), info_.colors.size() });
	return cmd;
}
