#include "ForwardRenderCommandBuffer.hpp"

#include "Commands/BindPipeline.hpp"

import Engine.Accel.Compile;
import Engine.Accel.Pipeline;
import Engine.Accel.Storage;
import Engine.Resource;

using namespace hg::engine::render::cmd;
using namespace hg::engine::graphics;
using namespace hg;

static void link(ref<nmpt<RenderCommand>> prev_, mref<ptr<RenderCommand>> next_);

/**/

ForwardRenderCommandBuffer::ForwardRenderCommandBuffer() noexcept :
	RenderCommandBuffer() {}

ForwardRenderCommandBuffer::ForwardRenderCommandBuffer(mref<this_type> other_) noexcept :
	RenderCommandBuffer(std::move(other_)) {}

GraphicsPipelineRComRef ForwardRenderCommandBuffer::createGraphicsPipelineImmediately(
	mref<smr<const accel::AccelerationEffect>> effect_,
	nmpt<void> specification_,
	nmpt<void> profile_
) {

	ptr<accel::AccelStorage> storage {};
	const accel::Permutation permutation {
		static_cast<accel::EffectProfile*>(profile_.get()),
		static_cast<accel::EffectSpecification*>(specification_.get())
	};

	auto pipeline = storage->getAccelPipeline(
		accel::calcStorageHash(permutation),
		accel::calcStorageHash(*effect_)
	);

	// TODO: Not implemented, always returns an empty reference.
	GraphicsPipelineRComRef rtr {};
	if (pipeline.empty()) {} else {}

	return rtr;
}

/**/

void link(ref<nmpt<RenderCommand>> prev_, mref<ptr<RenderCommand>> next_) {
	prev_->next = next_;
	prev_ = next_;
}
