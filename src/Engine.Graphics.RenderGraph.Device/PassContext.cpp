#include "PassContext.hpp"
import Engine.Accel.Effect;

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
	RequestFn request_,
	ptr<const Vector<AttachmentOps>> attachments_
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
	_request(std::move(request_)),
	_attachments(attachments_) {}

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
	// shortcut: a mixed-stage effect is silent here, log once per effect when materials can produce compute stages (W16.1)
	const auto kind = accel::pipelineKindOf(*_effect);
	if (not kind.has_value()) {
		return nullptr;
	}

	auto desc = PassPipelineDesc { _effect, _specialisation, std::move(state) };
	desc.kind = *kind;
	return _request(desc);
}

nmpt<const accel::AccelerationPipeline> PassContext::pipelineFor(EffectRef effect_) const {
	if (effect_ == nullptr || not _request) {
		return nullptr;
	}

	// shortcut: a mixed-stage effect is silent here, log once per effect when materials can produce compute stages (W16.1)
	const auto kind = accel::pipelineKindOf(*effect_);
	if (not kind.has_value()) {
		return nullptr;
	}

	auto desc = PassPipelineDesc { std::move(effect_), _specialisation, _fixed };
	desc.kind = *kind;
	return _request(desc);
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

cmd::RenderingAttachment PassContext::attachment(const ResourceView view_, const vk::ImageLayout layout_) const {
	::hg::assertrt(_attachments != nullptr);

	const auto found = std::ranges::find_if(*_attachments, [&](const auto& use_) { return overlaps(use_.view, view_); });
	::hg::assertrt(found != _attachments->end());

	return cmd::RenderingAttachment { view_, layout_, found->ops.load, found->ops.store, found->ops.clear.value_or(vk::ClearValue {}) };
}

math::uivec3 PassContext::extent(const ResourceHandle handle_) const {
	const auto& desc = _state.compiled()->graph().declaration.resources[handle_.index].desc;
	return resolve(std::get<ImageDesc>(desc).extent, _state.target());
}

DeviceResource PassContext::buffer(const ResourceHandle handle_) const {
	const auto found = _state.resource(handle_);
	::hg::assertrt(found.has_value() && found->buffer);
	return *found;
}

u64 PassContext::frame() const noexcept {
	return _frame;
}
