#include "PassContext.hpp"

import Engine.Accel.Effect;

using namespace hg::engine::render::graph;
using namespace hg::engine::render;
using namespace hg::engine;
using namespace hg;

namespace {
	/** The retained desc must not keep the effect or the material set alive past the request, also when the request throws. */
	struct EffectRelease {
		ref<PassPipelineDesc> desc;

		~EffectRelease() {
			desc.effect = {};
			desc.material = None;
		}
	};
}

PassContext::PassContext(
	ref<const FrameState> state_,
	ref<cmd::RenderCommandBuffer> commands_,
	nmpt<const accel::AccelerationPipeline> pipeline_,
	ref<const accel::FixedState> fixed_,
	const u32 maxViews_,
	const u64 frame_,
	ptr<const ValidFn> valid_,
	EffectRef effect_,
	ptr<const Specialisation> specialisation_,
	ptr<const RequestFn> request_,
	ptr<const Vector<AttachmentOps>> attachments_,
	ptr<PassPipelineDesc> scratch_
) noexcept :
	_state(state_),
	_commands(commands_),
	_pipeline(pipeline_),
	_fixed(fixed_),
	_maxViews(maxViews_),
	_frame(frame_),
	_valid(valid_),
	_effect(std::move(effect_)),
	_specialisation(specialisation_),
	_request(request_),
	_attachments(attachments_),
	_scratch(scratch_) {}

ref<PassPipelineDesc> PassContext::describe(EffectRef effect_) const {
	auto& desc = _scratch != nullptr ? *_scratch : _fallback;
	desc.effect = std::move(effect_);
	if (_specialisation != nullptr) {
		desc.specialisation.features = _specialisation->features;
	} else {
		desc.specialisation.features.clear();
	}
	desc.state = _fixed;
	desc.fallback = None;
	desc.material = None;
	return desc;
}

nmpt<const accel::AccelerationPipeline> PassContext::request(ref<PassPipelineDesc> desc_) const {
	const EffectRelease release { desc_ };
	return (*_request)(desc_);
}

bool PassContext::valid(const ResourceHandle handle_) const {
	return _valid == nullptr || not *_valid || (*_valid)(handle_);
}

ref<cmd::RenderCommandBuffer> PassContext::commands() const noexcept {
	return _commands;
}

nmpt<const accel::AccelerationPipeline> PassContext::pipeline() const noexcept {
	return _pipeline;
}

nmpt<const accel::AccelerationPipeline> PassContext::pipelineFor(const u32 viewMask_) const {
	::hg::assertrt(_maxViews > 0uL && viewMask_ != 0uL && std::bit_width(viewMask_) <= _maxViews);

	if (_effect == nullptr || _request == nullptr || not *_request) {
		return nullptr;
	}

	_lastMask = viewMask_;
	// shortcut: a mixed-stage effect is silent here, log once per effect when materials can produce compute stages (W16.1)
	const auto kind = accel::pipelineKindOf(*_effect);
	if (not kind.has_value()) {
		return nullptr;
	}

	auto& desc = describe(_effect);
	desc.kind = *kind;
	desc.state.viewMask = viewMask_;
	return request(desc);
}

nmpt<const accel::AccelerationPipeline> PassContext::pipelineFor(EffectRef effect_) const {
	if (effect_ == nullptr || _request == nullptr || not *_request) {
		return nullptr;
	}

	// shortcut: a mixed-stage effect is silent here, log once per effect when materials can produce compute stages (W16.1)
	const auto kind = accel::pipelineKindOf(*effect_);
	if (not kind.has_value()) {
		return nullptr;
	}

	auto& desc = describe(std::move(effect_));
	desc.kind = *kind;
	return request(desc);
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
