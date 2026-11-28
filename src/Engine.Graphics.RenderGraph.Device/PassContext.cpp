#include "PassContext.hpp"

using namespace hg::engine::render::graph;
using namespace hg::engine::render;
using namespace hg::engine;
using namespace hg;

PassContext::PassContext(
	ref<const FrameState> state_,
	ref<cmd::RenderCommandBuffer> commands_,
	nmpt<const accel::AccelerationPipeline> pipeline_,
	ref<const accel::FixedState> fixed_,
	const u32 maxViews_,
	const u64 frame_,
	ValidFn valid_,
	EffectRef effect_,
	Specialisation specialisation_,
	RequestFn request_
) noexcept :
	_state(state_),
	_commands(commands_),
	_pipeline(pipeline_),
	_fixed(fixed_),
	_maxViews(maxViews_),
	_frame(frame_),
	_valid(std::move(valid_)),
	_effect(std::move(effect_)),
	_specialisation(std::move(specialisation_)),
	_request(std::move(request_)) {}

bool PassContext::valid(const ResourceHandle handle_) const {
	return not _valid || _valid(handle_);
}

ref<cmd::RenderCommandBuffer> PassContext::commands() const noexcept {
	return _commands;
}

nmpt<const accel::AccelerationPipeline> PassContext::pipeline() const noexcept {
	return _pipeline;
}

nmpt<const accel::AccelerationPipeline> PassContext::pipelineFor(const u32 viewMask_) const {
	::hg::assertrt(_maxViews > 0uL && viewMask_ != 0uL && std::bit_width(viewMask_) <= _maxViews);

	if (_effect == nullptr || not _request) {
		return nullptr;
	}

	auto state = _fixed;
	state.viewMask = viewMask_;
	_lastMask = viewMask_;
	return _request(PassPipelineDesc { _effect, _specialisation, std::move(state) });
}

void PassContext::beginRendering(cmd::RenderingInfo info_) const {
	::hg::assertrt(info_.colors.size() == _fixed.colorFormats.size());

	if (_fixed.viewMask != 0uL) {
		if (info_.viewMask == 0uL) {
			info_.viewMask = _fixed.viewMask;
		}

		::hg::assertrt(info_.viewMask == _fixed.viewMask);

	} else if (_maxViews > 0uL) {
		// the layer bound holds by transitivity: the compiler checks maxViews <= layers (PassState.cpp)
		::hg::assertrt(info_.viewMask != 0uL && std::bit_width(info_.viewMask) <= _maxViews);

		::hg::assertrt(_lastMask == ~0u || info_.viewMask == _lastMask);

	} else {
		::hg::assertrt(info_.viewMask == 0uL);
	}

	_commands.beginRendering(std::move(info_));
}

u64 PassContext::frame() const noexcept {
	return _frame;
}
