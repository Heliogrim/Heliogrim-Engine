#include "Barrier.hpp"

#include "../RenderCommandAllocator.hpp"

using namespace hg::engine::render::cmd;
using namespace hg;

ptr<BarrierRCmd> BarrierRCmd::make(
	ref<RenderCommandAllocator> alloc_,
	const std::span<const vk::ImageMemoryBarrier2> images_,
	const std::span<const vk::BufferMemoryBarrier2> buffers_
) {
	auto* const cmd = alloc_.allocateCommandExtra<this_type>(
		images_.size_bytes() + buffers_.size_bytes(),
		Key {},
		static_cast<u32>(images_.size()),
		static_cast<u32>(buffers_.size())
	).value();
	std::ranges::uninitialized_copy(images_, std::span { cmd->imageData(), images_.size() });
	std::ranges::uninitialized_copy(buffers_, std::span { cmd->bufferData(), buffers_.size() });
	return cmd;
}
