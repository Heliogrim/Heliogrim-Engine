#include "PushConstants.hpp"

#include "../RenderCommandAllocator.hpp"

using namespace hg::engine::render::cmd;
using namespace hg;

ptr<PushConstantsRCmd> PushConstantsRCmd::make(
	ref<RenderCommandAllocator> alloc_,
	const u32 offset_,
	const std::span<const std::byte> data_
) {
	/* 128 bytes is the guaranteed maxPushConstantsSize floor */
	assertd(data_.size() <= 128uz);
	auto* const cmd = alloc_.allocateCommandExtra<this_type>(data_.size(), Key {}, offset_, static_cast<u32>(data_.size())).value();
	std::ranges::copy(data_, cmd->data());
	return cmd;
}
