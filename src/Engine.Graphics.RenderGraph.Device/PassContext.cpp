#include "PassContext.hpp"

using namespace hg::engine::render::graph;
using namespace hg::engine::render;
using namespace hg::engine;
using namespace hg;

PassContext::PassContext(
	ref<const FrameState> state_,
	ref<cmd::RenderCommandBuffer> commands_,
	nmpt<const accel::AccelerationPipeline> pipeline_,
	const u64 frame_,
	ValidFn valid_
) noexcept :
	_state(state_),
	_commands(commands_),
	_pipeline(pipeline_),
	_frame(frame_),
	_valid(std::move(valid_)) {}

bool PassContext::valid(const ResourceHandle handle_) const {
	return not _valid || _valid(handle_);
}

ref<cmd::RenderCommandBuffer> PassContext::commands() const noexcept {
	return _commands;
}

nmpt<const accel::AccelerationPipeline> PassContext::pipeline() const noexcept {
	return _pipeline;
}

u64 PassContext::frame() const noexcept {
	return _frame;
}
