#include "VkRCmdTranslator.hpp"

#include <cassert>

#include "VkResourceTable.hpp"

import Engine.Accel.Pass;
import Engine.Accel.Pipeline;
import Engine.Asserts;
import Engine.Common;
import Engine.Core;
import Engine.Graphics;
import Engine.Graphics.Core;
import Engine.Graphics.Render.Command;
import Engine.Reflect;

using namespace hg::driver::vk;
using namespace hg::engine::render;
using namespace hg::engine::accel;
using namespace hg;

namespace {
	// Same commit path as DrawDispatchRCmd; an empty layout yields no sets to bind
	template <typename State_>
	void commitBindings(ref<State_> state_) {
		auto active = state_.cmd.active();
		assert(active.has_value());
		assert(state_.srt.getActivePipeline() != nullptr);

		Vector<_::VkDescriptorSet> descriptorSets {};
		const auto result = state_.srt.commit(descriptorSets);
		::hg::assertrt(result);

		if (not descriptorSets.empty()) {
			active->bindDescriptor(reinterpret_cast<ref<Vector<::vk::DescriptorSet>>>(descriptorSets));
		}
	}
}

uptr<cmd::NativeBatch> VkRCmdTranslator::operator()(
	const ptr<const cmd::RenderCommandBuffer> commands_
) noexcept {

	assert(commands_->root());

	/**/
	auto batch = make_uptr<VkNativeBatch>();

	const auto device = engine::Graphics::get()->getCurrentDevice();
	auto* const ecpool = device->graphicsQueue()->pool();

	AccelCommandBuffer eccmd = ecpool->make();
	VkResourceTable rt {};

	/**/

	auto* state = new VkState(VkScopedCmdMgr { 0u, eccmd });
	auto iter = cmd::RenderCommandIterator { commands_->root().get() };

	while (iter.valid()) {
		visit(*iter++, [&](const auto& cmd_) { translate(*state, cmd_); });
	}

	rt.store(std::move(state->srt));
	delete state;

	/**/
	batch->add(make_uptr<AccelCommandBuffer>(std::move(eccmd)));
	batch->add(make_uptr<VkResourceTable>(std::move(rt)));
	/**/

	return batch;
}

void VkRCmdTranslator::record(
	const ptr<const cmd::RenderCommandBuffer> commands_,
	ref<Target> target_
) {

	assert(commands_->root());

	assert(dynamic_cast<VkTarget*>(std::addressof(target_)) != nullptr);
	auto& target = static_cast<VkTarget&>(target_);
	VkState state { VkScopedCmdMgr { 0u, target.cmd } };
	auto iter = cmd::RenderCommandIterator { commands_->root().get() };

	while (iter.valid()) {
		visit(*iter++, [&](const auto& cmd_) { translate(state, cmd_); });
	}

	target.tables.store(std::move(state.srt));
}

uptr<engine::render::cmd::NativeBatch> VkRCmdTranslator::operator()(
	const ptr<const engine::render::cmd::RenderCommandBuffer> commands_,
	mref<uptr<engine::render::cmd::NativeBatch>> reuse_
) noexcept {

	if (reuse_ == nullptr) {
		return (*this)(commands_);
	}

	/**/

	assert(commands_->root());
	assert(not reuse_->isFaf());

	/**/

	auto next = std::move(reuse_);
	auto* const batch = static_cast<const ptr<VkNativeBatch>>(next.get());

	/**/

	const auto device = engine::Graphics::get()->getCurrentDevice();
	auto* const ecpool = device->graphicsQueue()->pool();

	AccelCommandBuffer eccmd = ecpool->make();

	/**/

	auto& tables = batch->getResourceTables();
	while (tables.size() > 1) {
		tables.pop_back();
	}

	auto& rt = tables.front();
	rt->reset();
	auto srt = rt->makeScoped();

	/**/

	auto state = make_uptr<VkState>(VkScopedCmdMgr { 0u, eccmd }, std::move(*srt));
	auto iter = cmd::RenderCommandIterator { commands_->root().get() };

	while (iter.valid()) {
		visit(*iter++, [&](const auto& cmd_) { translate(*state, cmd_); });
	}

	*srt = std::move(state->srt);
	rt->merge(std::move(srt));
	state.reset();

	/**/

	batch->add(make_uptr<AccelCommandBuffer>(std::move(eccmd)));

	/**/

	return next;
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BeginRCmd& cmd_) {

	auto active = state_.cmd.active();
	active->begin(nullptr);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BeginAccelerationPassRCmd& cmd_) {

	auto active = state_.cmd.active();
	assert(active.has_value());

	const auto* const graphicsPass = Cast<VkGraphicsPass>(cmd_.data.pass.get());
	assert(graphicsPass);

	active->bindRenderPass(
		{
			.graphicsPass = *graphicsPass,
			.framebuffer = cmd_.data.framebuffer.load(),
			.subrecording = false,
			.clearValues = cmd_.data.clearValues
		}
	);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BeginSubPassRCmd& cmd_) {}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::NextSubpassRCmd& cmd_) {

	auto active = state_.cmd.active();
	assert(active.has_value());

	active->vkCommandBuffer().nextSubpass(::vk::SubpassContents::eInline);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::EndSubPassRCmd& cmd_) {}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::EndAccelerationPassRCmd& cmd_) {

	auto active = state_.cmd.active();
	assert(active.has_value());

	active->endRenderPass();
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::EndRCmd& cmd_) {

	auto active = state_.cmd.active();
	assert(active.has_value());

	active->end();
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindPipelineRCmd& cmd_) {

	auto active = state_.cmd.active();
	assert(active.has_value());

	// TODO: assert(active->getFeatureSet() & cmd_.featureSet);

	if (const auto* const computePipeline = Cast<engine::accel::ComputePipeline>(cmd_.pipeline.get())) {
		state_.srt.replaceActivePipeline(computePipeline);
		active->bindPipeline(computePipeline);
		return;
	}

	const auto* const graphicsPipeline = Cast<VkGraphicsPipeline>(cmd_.pipeline.get());
	assert(graphicsPipeline);

	state_.srt.replaceActivePipeline(graphicsPipeline);
	active->bindPipeline(graphicsPipeline);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindResourceTableRCmd& cmd_) {}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindIndexBufferRCmd& cmd_) {

	auto active = state_.cmd.active();
	assert(active.has_value());

	const auto& indexView = cmd_._indexBufferView;
	active->bindIndexBuffer(indexView);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindVertexBufferRCmd& cmd_) {

	auto active = state_.cmd.active();
	assert(active.has_value());

	const auto& vertexView = cmd_._vertexBufferView;
	active->bindVertexBuffer(0uL, vertexView);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindSkeletalMeshRCmd& cmd_) {}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindStaticMeshRCmd& cmd_) {}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindStorageBufferRCmd& cmd_) {

	const auto active = state_.cmd.active();
	assert(active.has_value());

	state_.srt.bind(cmd_._symbolId, cmd_._storageView);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindTextureRCmd& cmd_) {

	const auto active = state_.cmd.active();
	assert(active.has_value());

	state_.srt.bind(cmd_._symbolId, cmd_._textureView);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindTextureSamplerRCmd& cmd_) {

	const auto active = state_.cmd.active();
	assert(active.has_value());

	state_.srt.bind(cmd_._symbolId, cmd_._textureSampler);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindUniformBufferRCmd& cmd_) {

	const auto active = state_.cmd.active();
	assert(active.has_value());

	state_.srt.bind(cmd_._symbolId, cmd_._uniformView);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::DrawMeshRCmd& cmd_) {

	auto active = state_.cmd.active();
	assert(active.has_value());

	/* Ensure Resources */

	auto& srt = state_.srt;

	const auto activePipe = srt.getActivePipeline();
	assert(activePipe);

	/* Conditional Update */

	if (srt.isDirty()) {

		const auto isEffectivelyDirty = srt.isEffectivelyDirty(activePipe->getBindingLayout());

		if (isEffectivelyDirty) {
			Vector<_::VkDescriptorSet> descriptorSets {};
			const auto result = srt.commit(descriptorSets);
			assert(result);

			active->bindDescriptor(reinterpret_cast<ref<Vector<::vk::DescriptorSet>>>(descriptorSets));
		}

	}

	/**/

	constexpr static auto assumeTriangleTopology = 3uL;

	if (cmd_._indexedPrimitive) {

		active->drawIndexed(
			cmd_._instanceCount,
			cmd_._instanceOffset,
			cmd_._primitiveCount * assumeTriangleTopology,
			cmd_._primitiveOffset * assumeTriangleTopology,
			0uL
		);

	} else {

		active->draw(
			cmd_._instanceCount,
			cmd_._instanceOffset,
			cmd_._primitiveCount * assumeTriangleTopology,
			cmd_._primitiveOffset * assumeTriangleTopology
		);
	}
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::DrawSkeletalMeshRCmd& cmd_) {}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::DrawDispatchRCmd& cmd_) {

	auto active = state_.cmd.active();
	assert(active.has_value());

	/* Ensure Resources */

	auto& srt = state_.srt;

	const auto activePipe = srt.getActivePipeline();
	assert(activePipe);

	/* Conditional Update */

	const bool dirtyBindings = true;
	const bool dirtyEffectiveBindings = true;

	if (dirtyEffectiveBindings) {
		Vector<_::VkDescriptorSet> descriptorSets {};
		const auto result = srt.commit(descriptorSets);
		assert(result);

		active->bindDescriptor(reinterpret_cast<ref<Vector<::vk::DescriptorSet>>>(descriptorSets));
	}

	/**/

	if (cmd_._indexedPrimitive) {

		active->drawIndexed(
			cmd_._instanceCount,
			cmd_._instanceOffset,
			cmd_._vertexCount,
			cmd_._vertexOffset,
			0uL
		);

	} else {

		active->draw(
			cmd_._instanceCount,
			cmd_._instanceOffset,
			cmd_._vertexCount,
			cmd_._vertexOffset
		);
	}
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::DrawDispatchIndirectRCmd& cmd_) {

	auto active = state_.cmd.active();
	assert(active.has_value());

	commitBindings(state_);
	const auto vkCmd = active->vkCommandBuffer();
	if (cmd_.indexedPrimitive) {
		vkCmd.drawIndexedIndirect(cmd_.buffer, cmd_.offset, cmd_.count, sizeof(::vk::DrawIndexedIndirectCommand));
	} else {
		vkCmd.drawIndirect(cmd_.buffer, cmd_.offset, cmd_.count, sizeof(::vk::DrawIndirectCommand));
	}
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::DispatchRCmd& cmd_) {
	auto active = state_.cmd.active();
	assert(active.has_value());
	commitBindings(state_);
	active->vkCommandBuffer().dispatch(cmd_.x, cmd_.y, cmd_.z);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::DispatchIndirectRCmd& cmd_) {
	auto active = state_.cmd.active();
	assert(active.has_value());
	commitBindings(state_);
	active->vkCommandBuffer().dispatchIndirect(cmd_.buffer, cmd_.offset);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BeginRenderingRCmd& cmd_) {
	auto active = state_.cmd.active();
	assert(active.has_value());

	const auto convert = [](ref<const cmd::RenderingAttachment> a_) {
		return ::vk::RenderingAttachmentInfo {
			a_.view, a_.layout, ::vk::ResolveModeFlagBits::eNone, nullptr, ::vk::ImageLayout::eUndefined, a_.load, a_.store,
			a_.clear
		};
	};

	Vector<::vk::RenderingAttachmentInfo> colors {};
	for (const auto& color : cmd_.info.colors) {
		colors.push_back(convert(color));
	}
	const auto depth = cmd_.info.depth.has_value() ? convert(cmd_.info.depth.value()) : ::vk::RenderingAttachmentInfo {};

	::vk::RenderingInfo info {
		::vk::RenderingFlags {}, cmd_.info.area, cmd_.info.layers, 0uL, static_cast<u32>(colors.size()), colors.data(),
		cmd_.info.depth.has_value() ? &depth : nullptr
	};
	active->vkCommandBuffer().beginRendering(info);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::EndRenderingRCmd&) {
	auto active = state_.cmd.active();
	assert(active.has_value());
	active->vkCommandBuffer().endRendering();
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BarrierRCmd& cmd_) {
	auto active = state_.cmd.active();
	assert(active.has_value());

	const auto& b = cmd_.barriers;
	::vk::DependencyInfo dep {
		::vk::DependencyFlags {}, 0uL, nullptr, static_cast<u32>(b.buffers.size()), b.buffers.data(),
		static_cast<u32>(b.images.size()), b.images.data()
	};
	active->vkCommandBuffer().pipelineBarrier2(dep);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::LambdaRCmd& cmd_) {

	auto active = state_.cmd.active();
	assert(active.has_value());

	(cmd_.fn)(active.value());
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::AttachResourceRCmd& cmd_) {

	auto active = state_.cmd.active();
	assert(active.has_value());

	state_.srt.attach(cmd_.attached());

}
