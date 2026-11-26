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
	void commitBindings(const ptr<State_> state_) {
		auto active = state_->cmd.active();
		assert(active.has_value());
		assert(state_->srt.getActivePipeline() != nullptr);

		Vector<_::VkDescriptorSet> descriptorSets {};
		const auto result = state_->srt.commit(descriptorSets);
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
		(*iter++)(state, this);
	}

	rt.store(std::move(state->srt));
	delete state;

	/**/
	batch->add(make_uptr<AccelCommandBuffer>(std::move(eccmd)));
	batch->add(make_uptr<VkResourceTable>(std::move(rt)));
	/**/

	return batch;
}

VkResourceTable VkRCmdTranslator::record(
	const ptr<const cmd::RenderCommandBuffer> commands_,
	ref<AccelCommandBuffer> into_
) {

	assert(commands_->root());

	VkResourceTable rt {};
	auto state = make_uptr<VkState>(VkScopedCmdMgr { 0u, into_ });
	auto iter = cmd::RenderCommandIterator { commands_->root().get() };

	while (iter.valid()) {
		(*iter++)(state.get(), this);
	}

	rt.store(std::move(state->srt));
	return rt;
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
		(*iter++)(state.get(), this);
	}

	*srt = std::move(state->srt);
	rt->merge(std::move(srt));
	state.reset();

	/**/

	batch->add(make_uptr<AccelCommandBuffer>(std::move(eccmd)));

	/**/

	return next;
}

void VkRCmdTranslator::translate(ptr<State> state_, ptr<const cmd::RenderCommand>) noexcept {}

void VkRCmdTranslator::translate(const ptr<State> state_, ptr<const cmd::BeginRCmd> cmd_) noexcept {

	auto active = static_cast<VkState*>(state_)->cmd.active();
	active->begin(nullptr);
}

void VkRCmdTranslator::translate(
	const ptr<State> state_,
	const ptr<const cmd::BeginAccelerationPassRCmd> cmd_
) noexcept {

	auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());

	const auto* const graphicsPass = Cast<VkGraphicsPass>(cmd_->data.pass.get());
	assert(graphicsPass);

	active->bindRenderPass(
		{
			.graphicsPass = *graphicsPass,
			.framebuffer = cmd_->data.framebuffer.load(),
			.subrecording = false,
			.clearValues = cmd_->data.clearValues
		}
	);
}

void VkRCmdTranslator::translate(ptr<State> state_, ptr<const cmd::BeginSubPassRCmd> cmd_) noexcept {}

void VkRCmdTranslator::translate(const ptr<State> state_, ptr<const cmd::NextSubpassRCmd> cmd_) noexcept {

	auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());

	active->vkCommandBuffer().nextSubpass(::vk::SubpassContents::eInline);
}

void VkRCmdTranslator::translate(ptr<State> state_, ptr<const cmd::EndSubPassRCmd> cmd_) noexcept {}

void VkRCmdTranslator::translate(const ptr<State> state_, ptr<const cmd::EndAccelerationPassRCmd> cmd_) noexcept {

	auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());

	active->endRenderPass();
}

void VkRCmdTranslator::translate(const ptr<State> state_, ptr<const cmd::EndRCmd> cmd_) noexcept {

	auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());

	active->end();
}

void VkRCmdTranslator::translate(const ptr<State> state_, const ptr<const cmd::BindPipelineRCmd> cmd_) noexcept {

	auto* const state = static_cast<VkState*>(state_);

	auto active = state->cmd.active();
	assert(active.has_value());

	// TODO: assert(active->getFeatureSet() & cmd_->featureSet);

	if (const auto* const computePipeline = Cast<engine::accel::ComputePipeline>(cmd_->pipeline.get())) {
		state->srt.replaceActivePipeline(computePipeline);
		active->bindPipeline(computePipeline);
		return;
	}

	const auto* const graphicsPipeline = Cast<VkGraphicsPipeline>(cmd_->pipeline.get());
	assert(graphicsPipeline);

	state->srt.replaceActivePipeline(graphicsPipeline);
	active->bindPipeline(graphicsPipeline);
}

void VkRCmdTranslator::translate(ptr<State> state_, ptr<const cmd::BindResourceTableRCmd> cmd_) noexcept {}

void VkRCmdTranslator::translate(const ptr<State> state_, const ptr<const cmd::BindIndexBufferRCmd> cmd_) noexcept {

	auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());

	const auto& indexView = cmd_->_indexBufferView;
	active->bindIndexBuffer(indexView);
}

void VkRCmdTranslator::translate(const ptr<State> state_, const ptr<const cmd::BindVertexBufferRCmd> cmd_) noexcept {

	auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());

	const auto& vertexView = cmd_->_vertexBufferView;
	active->bindVertexBuffer(0uL, vertexView);
}

void VkRCmdTranslator::translate(ptr<State> state_, ptr<const cmd::BindSkeletalMeshRCmd> cmd_) noexcept {}

void VkRCmdTranslator::translate(ptr<State> state_, ptr<const cmd::BindStaticMeshRCmd> cmd_) noexcept {}

void VkRCmdTranslator::translate(ptr<State> state_, ptr<const cmd::BindStorageBufferRCmd> cmd_) noexcept {

	const auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());

	static_cast<VkState*>(state_)->srt.bind(cmd_->_symbolId, cmd_->_storageView);
}

void VkRCmdTranslator::translate(ptr<State> state_, ptr<const cmd::BindTextureRCmd> cmd_) noexcept {

	const auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());

	static_cast<VkState*>(state_)->srt.bind(cmd_->_symbolId, cmd_->_textureView);
}

void VkRCmdTranslator::translate(
	ptr<State> state_,
	ptr<const cmd::BindTextureSamplerRCmd> cmd_
) noexcept {

	const auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());

	static_cast<VkState*>(state_)->srt.bind(cmd_->_symbolId, cmd_->_textureSampler);
}

void VkRCmdTranslator::translate(ptr<State> state_, ptr<const cmd::BindUniformBufferRCmd> cmd_) noexcept {

	const auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());

	static_cast<VkState*>(state_)->srt.bind(cmd_->_symbolId, cmd_->_uniformView);
}

void VkRCmdTranslator::translate(ptr<State> state_, ptr<const cmd::DrawMeshRCmd> cmd_) noexcept {

	auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());

	/* Ensure Resources */

	auto& srt = static_cast<VkState*>(state_)->srt;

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

	if (cmd_->_indexedPrimitive) {

		active->drawIndexed(
			cmd_->_instanceCount,
			cmd_->_instanceOffset,
			cmd_->_primitiveCount * assumeTriangleTopology,
			cmd_->_primitiveOffset * assumeTriangleTopology,
			0uL
		);

	} else {

		active->draw(
			cmd_->_instanceCount,
			cmd_->_instanceOffset,
			cmd_->_primitiveCount * assumeTriangleTopology,
			cmd_->_primitiveOffset * assumeTriangleTopology
		);
	}
}

void VkRCmdTranslator::translate(ptr<State> state_, ptr<const cmd::DrawSkeletalMeshRCmd> cmd_) noexcept {}

void VkRCmdTranslator::translate(const ptr<State> state_, const ptr<const cmd::DrawDispatchRCmd> cmd_) noexcept {

	auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());

	/* Ensure Resources */

	auto& srt = static_cast<VkState*>(state_)->srt;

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

	if (cmd_->_indexedPrimitive) {

		active->drawIndexed(
			cmd_->_instanceCount,
			cmd_->_instanceOffset,
			cmd_->_vertexCount,
			cmd_->_vertexOffset,
			0uL
		);

	} else {

		active->draw(
			cmd_->_instanceCount,
			cmd_->_instanceOffset,
			cmd_->_vertexCount,
			cmd_->_vertexOffset
		);
	}
}

void VkRCmdTranslator::translate(
	const ptr<State> state_,
	const ptr<const cmd::DrawDispatchIndirectRCmd> cmd_
) noexcept {

	auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());

	commitBindings(static_cast<VkState*>(state_));
	const auto vkCmd = active->vkCommandBuffer();
	if (cmd_->indexedPrimitive) {
		vkCmd.drawIndexedIndirect(cmd_->buffer, cmd_->offset, cmd_->count, sizeof(::vk::DrawIndexedIndirectCommand));
	} else {
		vkCmd.drawIndirect(cmd_->buffer, cmd_->offset, cmd_->count, sizeof(::vk::DrawIndirectCommand));
	}
}

void VkRCmdTranslator::translate(const ptr<State> state_, const ptr<const cmd::DispatchRCmd> cmd_) noexcept {
	auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());
	commitBindings(static_cast<VkState*>(state_));
	active->vkCommandBuffer().dispatch(cmd_->x, cmd_->y, cmd_->z);
}

void VkRCmdTranslator::translate(const ptr<State> state_, const ptr<const cmd::DispatchIndirectRCmd> cmd_) noexcept {
	auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());
	commitBindings(static_cast<VkState*>(state_));
	active->vkCommandBuffer().dispatchIndirect(cmd_->buffer, cmd_->offset);
}

void VkRCmdTranslator::translate(const ptr<State> state_, const ptr<const cmd::BeginRenderingRCmd> cmd_) noexcept {
	auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());

	const auto convert = [](ref<const cmd::RenderingAttachment> a_) {
		return ::vk::RenderingAttachmentInfo {
			a_.view, a_.layout, ::vk::ResolveModeFlagBits::eNone, nullptr, ::vk::ImageLayout::eUndefined, a_.load, a_.store,
			a_.clear
		};
	};

	Vector<::vk::RenderingAttachmentInfo> colors {};
	for (const auto& color : cmd_->info.colors) {
		colors.push_back(convert(color));
	}
	const auto depth = cmd_->info.depth.has_value() ? convert(cmd_->info.depth.value()) : ::vk::RenderingAttachmentInfo {};

	::vk::RenderingInfo info {
		::vk::RenderingFlags {}, cmd_->info.area, cmd_->info.layers, 0uL, static_cast<u32>(colors.size()), colors.data(),
		cmd_->info.depth.has_value() ? &depth : nullptr
	};
	active->vkCommandBuffer().beginRendering(info);
}

void VkRCmdTranslator::translate(const ptr<State> state_, const ptr<const cmd::EndRenderingRCmd>) noexcept {
	auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());
	active->vkCommandBuffer().endRendering();
}

void VkRCmdTranslator::translate(const ptr<State> state_, const ptr<const cmd::BarrierRCmd> cmd_) noexcept {
	auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());

	const auto& b = cmd_->barriers;
	::vk::DependencyInfo dep {
		::vk::DependencyFlags {}, 0uL, nullptr, static_cast<u32>(b.buffers.size()), b.buffers.data(),
		static_cast<u32>(b.images.size()), b.images.data()
	};
	active->vkCommandBuffer().pipelineBarrier2(dep);
}

void VkRCmdTranslator::translate(ptr<State> state_, ptr<const cmd::LambdaRCmd> cmd_) noexcept {

	auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());

	(cmd_->fn)(active.value());
}

void VkRCmdTranslator::translate(ptr<State> state_, ptr<const cmd::AttachResourceRCmd> cmd_) noexcept {

	auto active = static_cast<VkState*>(state_)->cmd.active();
	assert(active.has_value());

	static_cast<VkState*>(state_)->srt.attach(cmd_->attached());

}
