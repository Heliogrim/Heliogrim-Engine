#include "BindUniformData.hpp"

#include "../RenderCommandAllocator.hpp"

using namespace hg::engine::render::cmd;
using namespace hg;

ptr<BindUniformDataRCmd> BindUniformDataRCmd::make(
	ref<RenderCommandAllocator> alloc_,
	const StringView id_,
	const std::span<const std::byte> data_
) {
	// shortcut: 4 KiB inline cap is assert-only, move larger data to graph buffers when a body needs it
	assertrt(data_.size() <= maxSize);
	auto* const cmd = alloc_.allocateCommandExtra<this_type>(data_.size(), Key {}, id_, static_cast<u32>(data_.size())).value();
	std::ranges::copy(data_, cmd->data());
	return cmd;
}
