#include "VkRCmdTranslator.hpp"

#include <cassert>

#include "VkDescriptorWriter.hpp"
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
	/** Hands the scratch back even when a translate throws, so its capacity survives. */
	template <typename State_>
	struct TargetRestore {
		ref<VkTarget> target;
		ref<State_> state;

		~TargetRestore() {
			if (target.bindings != nullptr) {
				state.bindings.clear();
				*target.bindings = std::move(state.bindings);
			}
		}
	};

	template <typename State_>
	void legacyOnly(const State_& state_, const char* name_);

	template <typename State_>
	void v2Only(const State_& state_, const char* name_);

	template <typename State_>
	void commitBindings(ref<State_> state_);

	/** Index into `VkState::setZero`. */
	[[nodiscard]] size_t bindPointOf(ref<const AccelerationPipeline> pipeline_);
}

uptr<cmd::NativeBatch> VkRCmdTranslator::operator()(
	const ptr<const cmd::RenderCommandBuffer> commands_
) noexcept {

	assert(commands_->root());

	/**/
	auto batch = make_uptr<VkNativeBatch>();

	const auto device = engine::Graphics::get()->getCurrentDevice();
	auto* const ecpool = device->graphicsQueue()->pool();

	auto eccmd = AccelCommandBuffer { ecpool->make() };
	auto rt = VkResourceTable {};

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

	// Vulkan is the only backend translator, so every target it receives is a VkTarget.
	auto& target = static_cast<VkTarget&>(target_);
	auto state = VkState { VkScopedCmdMgr { 0u, target.cmd } };
	state.v2 = std::addressof(target);
	if (target.bindings != nullptr) {
		state.bindings = std::move(*target.bindings);
		state.bindings.clear();
	}

	const TargetRestore restore { target, state };

	auto iter = cmd::RenderCommandIterator { commands_->root().get() };

	while (iter.valid()) {
		visit(*iter++, [&](const auto& cmd_) { translate(state, cmd_); });
	}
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

	auto eccmd = AccelCommandBuffer { ecpool->make() };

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

void VkRCmdTranslator::bindPipeline(ref<VkState> state_, ptr<const engine::accel::AccelerationPipeline> pipeline_) {

	auto active = state_.cmd.active();
	assert(active.has_value());

	if (const auto* const computePipeline = Cast<engine::accel::ComputePipeline>(pipeline_)) {
		state_.srt.replaceActivePipeline(computePipeline);
		state_.pipeline = computePipeline;
		state_.dirty = true;
		active->bindPipeline(computePipeline);
		return;
	}

	const auto* const graphicsPipeline = Cast<VkGraphicsPipeline>(pipeline_);
	assert(graphicsPipeline);

	state_.srt.replaceActivePipeline(graphicsPipeline);
	state_.pipeline = graphicsPipeline;
	state_.dirty = true;
	active->bindPipeline(graphicsPipeline);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindPipelineRCmd& cmd_) {
	// TODO: assert(active->getFeatureSet() & cmd_.featureSet);
	bindPipeline(state_, cmd_.pipeline.get());
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindPipelineRefRCmd& cmd_) {
	bindPipeline(state_, cmd_.pipeline.get());
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindResourceTableRCmd& cmd_) {
	legacyOnly(state_, "BindResourceTable");
}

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
	legacyOnly(state_, "BindStorageBuffer");

	const auto active = state_.cmd.active();
	assert(active.has_value());

	state_.srt.bind(cmd_._symbolId, cmd_._storageView);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindTextureRCmd& cmd_) {
	legacyOnly(state_, "BindTexture");

	const auto active = state_.cmd.active();
	assert(active.has_value());

	state_.srt.bind(cmd_._symbolId, cmd_._textureView);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindTextureSamplerRCmd& cmd_) {
	legacyOnly(state_, "BindTextureSampler");

	const auto active = state_.cmd.active();
	assert(active.has_value());

	state_.srt.bind(cmd_._symbolId, cmd_._textureSampler);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindUniformBufferRCmd& cmd_) {
	legacyOnly(state_, "BindUniformBuffer");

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

	if (state_.v2 != nullptr) {
		flush(state_);
	} else if (srt.isDirty()) {

		const auto isEffectivelyDirty = srt.isEffectivelyDirty(activePipe->getBindingLayout());

		if (isEffectivelyDirty) {
			auto descriptorSets = Vector<_::VkDescriptorSet> {};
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

	const auto dirtyBindings = true;
	const auto dirtyEffectiveBindings = true;

	if (state_.v2 != nullptr) {
		flush(state_);
	} else if (dirtyEffectiveBindings) {
		auto descriptorSets = Vector<_::VkDescriptorSet> {};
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

	if (state_.v2 != nullptr) {
		flush(state_);
	} else {
		commitBindings(state_);
	}

	const auto vkCmd = active->vkCommandBuffer();

	const auto& view = cmd_.view;
	const auto buffer = static_cast<::vk::Buffer>(view.buffer);

	if (cmd_.indexedPrimitive) {
		::hg::assertrt(
			view.commandSize == engine::graphics::IndirectBufferView::drawIndexedCommandSize &&
				"drawIndexedIndirect needs a forDrawIndexed view"
		);
		vkCmd.drawIndexedIndirect(buffer, view.offset, view.count, view.stride);
	} else {
		::hg::assertrt(
			view.commandSize == engine::graphics::IndirectBufferView::drawCommandSize && "drawIndirect needs a forDraw view"
		);
		vkCmd.drawIndirect(buffer, view.offset, view.count, view.stride);
	}
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::DrawIndexedIndirectCountRCmd& cmd_) {
	v2Only(state_, "DrawIndexedIndirectCount");
	flush(state_);

	auto active = state_.cmd.active();
	assert(active.has_value());
	const auto vkCmd = active->vkCommandBuffer();

	const auto& view = cmd_.view;
	const auto commands = static_cast<::vk::Buffer>(view.commands.buffer);
	const auto counts = static_cast<::vk::Buffer>(view.countBuffer);

	// u64, so the last step past `count` cannot wrap
	auto first = 0uLL;
	::hg::assertrt(view.drawCountLimit != 0uL);
	for (u32 i = 0uL; first < view.commands.count; ++i, first += view.drawCountLimit) {
		vkCmd.drawIndexedIndirectCount(
			commands,
			view.commands.offset + first * view.commands.stride,
			counts,
			view.countOffset + 4uLL * i,
			static_cast<u32>(std::min<u64>(view.drawCountLimit, view.commands.count - first)),
			view.commands.stride
		);
	}
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::DispatchRCmd& cmd_) {

	auto active = state_.cmd.active();
	assert(active.has_value());

	if (state_.v2 != nullptr) {
		flush(state_);
	} else {
		commitBindings(state_);
	}

	active->vkCommandBuffer().dispatch(cmd_.x, cmd_.y, cmd_.z);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::DispatchIndirectRCmd& cmd_) {

	auto active = state_.cmd.active();
	assert(active.has_value());

	if (state_.v2 != nullptr) {
		flush(state_);
	} else {
		commitBindings(state_);
	}

	active->vkCommandBuffer().dispatchIndirect(static_cast<::vk::Buffer>(cmd_.view.buffer), cmd_.view.offset);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BeginRenderingRCmd& cmd_) {

	auto active = state_.cmd.active();
	assert(active.has_value());

	// Only reachable via `record`; the noexcept legacy `operator()` never records BeginRendering.
	if (state_.v2 == nullptr) {
		throw std::runtime_error("BeginRendering needs a graph resolver");
	}

	const auto convert = [&resolver = state_.v2->resolver](ref<const cmd::RenderingAttachment> a_) {
		return ::vk::RenderingAttachmentInfo {
			::vk::ImageView { resolver.view(a_.view) }, a_.layout, ::vk::ResolveModeFlagBits::eNone, nullptr, ::vk::ImageLayout::eUndefined, a_.load, a_.store,
			a_.clear
		};
	};

	const auto source = cmd_.colors();
	::hg::assertrt(source.size() <= 8uz);
	auto colors = std::array<::vk::RenderingAttachmentInfo, 8uz> {};
	for (auto i = 0uz; i < source.size(); ++i) {
		colors[i] = convert(source[i]);
	}

	const auto depth = cmd_.depth.has_value() ? convert(cmd_.depth.value()) : ::vk::RenderingAttachmentInfo {};

	auto info = ::vk::RenderingInfo {
		::vk::RenderingFlags {}, cmd_.area, cmd_.layers, cmd_.viewMask, static_cast<u32>(source.size()), colors.data(),
		cmd_.depth.has_value() ? &depth : nullptr
	};

	active->vkCommandBuffer().beginRendering(info);

	const auto& a = cmd_.area;
	const auto viewport = ::vk::Viewport { static_cast<float>(a.offset.x), static_cast<float>(a.offset.y), static_cast<float>(a.extent.width), static_cast<float>(a.extent.height), 0.F, 1.F };

	active->vkCommandBuffer().setViewport(0u, viewport);
	active->vkCommandBuffer().setScissor(0u, a);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::EndRenderingRCmd&) {

	auto active = state_.cmd.active();
	assert(active.has_value());

	active->vkCommandBuffer().endRendering();
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BarrierRCmd& cmd_) {

	auto active = state_.cmd.active();
	assert(active.has_value());

	const auto images = cmd_.images();
	const auto buffers = cmd_.buffers();
	auto dep = ::vk::DependencyInfo {
		::vk::DependencyFlags {}, 0uL, nullptr, static_cast<u32>(buffers.size()), buffers.data(),
		static_cast<u32>(images.size()), images.data()
	};

	active->vkCommandBuffer().pipelineBarrier2(dep);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::LambdaRCmd& cmd_) {

	auto active = state_.cmd.active();
	assert(active.has_value());

	(cmd_.fn)(active.value());

	// The lambda may have bound other layouts, which disturbs set 0 and above ("Pipeline Layout Compatibility", design 11.2).
	state_.setZero = {};
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::AttachResourceRCmd& cmd_) {
	legacyOnly(state_, "AttachResource");

	auto active = state_.cmd.active();
	assert(active.has_value());

	state_.srt.attach(cmd_.attached());
}

/**/

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindImageRCmd& cmd_) {
	state_.bind(cmd_.id, cmd_.view);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindMaterialImageRCmd& cmd_) {
	state_.bind(cmd_.id, VkExternalImage { cmd_.views() });
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindBufferRCmd& cmd_) {
	v2Only(state_, "BindBuffer");

	state_.bind(cmd_.id, VkBufferRange { state_.v2->resolver.buffer(cmd_.buffer), cmd_.offset, cmd_.size, cmd_.buffer });
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindSamplerRCmd& cmd_) {
	state_.bind(cmd_.id, cmd_.desc);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BindUniformDataRCmd& cmd_) {
	v2Only(state_, "BindUniformData");

	const auto bytes = cmd_.bytes();
	const auto slice = state_.v2->uploads.allocate(bytes.size(), state_.v2->uploads.minAlignment());
	std::memcpy(slice.mapped, bytes.data(), bytes.size());
	state_.bind(cmd_.id, slice);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::PushConstantsRCmd& cmd_) {
	if (state_.pipeline == nullptr) {
		throw std::runtime_error("pushConstants without a bound pipeline.");
	}

	assert(cmd_.offset % 4u == 0u && cmd_.size % 4u == 0u);
	if (cmd_.offset % 4u != 0u || cmd_.size % 4u != 0u) {
		throw std::runtime_error("pushConstants offset and size must be multiples of 4.");
	}

	/* every byte must lie in a declared range; the stages are those of exactly the ranges covering it (VUID-vkCmdPushConstants-offset-01795/01796) */
	const auto begin = cmd_.offset;
	const auto end = cmd_.offset + cmd_.size;
	const auto& ranges = state_.pipeline->getBindingLayout().constants;
	auto stages = ::vk::ShaderStageFlags {};
	for (auto at = begin; at < end; ++at) {
		auto covered = false;
		for (const auto& range : ranges) {
			if (at < range.offset || at >= range.offset + range.size) {
				continue;
			}

			covered = true;
			if (range.stages & StageFlagBits::eVertex) {
				stages |= ::vk::ShaderStageFlagBits::eVertex;
			}

			if (range.stages & StageFlagBits::eFragment) {
				stages |= ::vk::ShaderStageFlagBits::eFragment;
			}

			if (range.stages & StageFlagBits::eCompute) {
				stages |= ::vk::ShaderStageFlagBits::eCompute;
			}

			if (range.stages & StageFlagBits::eGeometry) {
				stages |= ::vk::ShaderStageFlagBits::eGeometry;
			}

			if (range.stages & StageFlagBits::eTessellationEval) {
				stages |= ::vk::ShaderStageFlagBits::eTessellationEvaluation;
			}

			if (range.stages & StageFlagBits::eTessellationCtrl) {
				stages |= ::vk::ShaderStageFlagBits::eTessellationControl;
			}

		}

		if (not covered) {
			throw std::runtime_error("pushConstants range is not fully covered by the push constant ranges of the pipeline.");
		}
	}

	// The set-0 layouts declare their push range for all stages (VUID-vkCmdPushConstants-offset-01796).
	if (state_.pipeline->getBindingLayout().bindless) {
		stages = ::vk::ShaderStageFlagBits::eAll;

	} else {
		state_.setZero[bindPointOf(*state_.pipeline)] = false;
	}

	auto active = state_.cmd.active();
	assert(active.has_value());
	active->pushConstants(stages, cmd_.offset, cmd_.size, cmd_.bytes().data());
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::CopyRCmd& cmd_) {
	v2Only(state_, "Copy");

	const auto& resolver = state_.v2->resolver;
	const auto image = resolver.image(cmd_.src.handle);
	const auto buffer = resolver.buffer(cmd_.dst);
	// A copy takes exactly one aspect; whole-view handles carry several, so mask by the image format, then take the lowest set bit.
	const auto bits = static_cast<VkImageAspectFlags>(engine::render::graph::aspectsOf(resolver.format(cmd_.src.handle), cmd_.src));
	if (bits == 0u) {
		throw std::runtime_error("copy aspect does not exist in the image format.");
	}

	const auto aspect = static_cast<::vk::ImageAspectFlags>(bits & (~bits + 1u));
	// shortcut: a remaining layer range copies a single layer, upgrade when layered copies are needed.
	const auto layers = cmd_.src.layers.count == engine::render::graph::Range::remaining ? 1u : cmd_.src.layers.count;
	const auto region = ::vk::BufferImageCopy {
		0uLL, 0u, 0u,
		::vk::ImageSubresourceLayers { aspect, cmd_.src.mips.first, cmd_.src.layers.first, layers },
		::vk::Offset3D {}, ::vk::Extent3D { cmd_.width, cmd_.height, cmd_.depth }
	};

	auto active = state_.cmd.active();
	active->vkCommandBuffer().copyImageToBuffer(
		static_cast<::vk::Image>(image), ::vk::ImageLayout::eTransferSrcOptimal, static_cast<::vk::Buffer>(buffer), region
	);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::CopyBufferRCmd& cmd_) {
	v2Only(state_, "CopyBuffer");

	const auto& resolver = state_.v2->resolver;
	::hg::assertrt(cmd_.bytes > 0uLL && "CopyBuffer bytes must not be empty (Vulkan needs size > 0).");
	::hg::assertrt(
		cmd_.bytes <= resolver.bufferSize(cmd_.src) && cmd_.bytes <= resolver.bufferSize(cmd_.dst) && "CopyBuffer bytes exceed a buffer."
	);

	const auto region = ::vk::BufferCopy2 { 0uLL, 0uLL, cmd_.bytes };
	const auto info = ::vk::CopyBufferInfo2 {
		static_cast<::vk::Buffer>(resolver.buffer(cmd_.src)), static_cast<::vk::Buffer>(resolver.buffer(cmd_.dst)), region
	};
	state_.cmd.active()->vkCommandBuffer().copyBuffer2(info);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::FillBufferRCmd& cmd_) {
	v2Only(state_, "FillBuffer");

	const auto& resolver = state_.v2->resolver;
	::hg::assertrt(cmd_.offset % 4uLL == 0uLL && "FillBuffer offset must be a multiple of 4 (VUID-vkCmdFillBuffer-dstOffset-00025).");
	::hg::assertrt(cmd_.size % 4uLL == 0uLL && "FillBuffer size must be a multiple of 4 (VUID-vkCmdFillBuffer-size-00028).");
	::hg::assertrt(cmd_.size > 0uLL && "FillBuffer size must not be empty (VUID-vkCmdFillBuffer-size-00026).");
	::hg::assertrt(
		cmd_.offset <= resolver.bufferSize(cmd_.dst) && cmd_.size <= resolver.bufferSize(cmd_.dst) - cmd_.offset &&
			"FillBuffer range exceeds the buffer (VUID-vkCmdFillBuffer-dstOffset-00024, size-00027)."
	);

	state_.cmd.active()->vkCommandBuffer().fillBuffer(
		static_cast<::vk::Buffer>(resolver.buffer(cmd_.dst)), cmd_.offset, cmd_.size, cmd_.value
	);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::UploadBufferRCmd& cmd_) {
	v2Only(state_, "UploadBuffer");

	if (cmd_.regions.empty()) {
		return;
	}

	auto& uploads = state_.v2->uploads;
	const auto slice = uploads.allocate(cmd_.bytes.size(), uploads.minAlignment());
	std::memcpy(slice.mapped, cmd_.bytes.data(), cmd_.bytes.size());

	auto copies = Vector<::vk::BufferCopy2> {};
	copies.reserve(cmd_.regions.size());
	auto running = 0uLL;
	for (const auto& region : cmd_.regions) {
		::hg::assertrt(region.size > 0uLL && "UploadBuffer region must not be empty (Vulkan needs size > 0).");
		::hg::assertrt(
			region.size % 4uLL == 0uLL && region.dstOffset % 4uLL == 0uLL && "UploadBuffer regions need 4-byte aligned size and dst offset."
		);
		copies.push_back(::vk::BufferCopy2 { slice.offset + running, region.dstOffset, region.size });
		running += region.size;
	}
	::hg::assertrt(running == cmd_.bytes.size() && "UploadBuffer bytes must equal the sum of region sizes.");

	const auto info = ::vk::CopyBufferInfo2 {
		static_cast<::vk::Buffer>(slice.buffer), static_cast<::vk::Buffer>(state_.v2->resolver.buffer(cmd_.dst)), copies
	};
	state_.cmd.active()->vkCommandBuffer().copyBuffer2(info);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::ResetTimestampsRCmd& cmd_) {
	v2Only(state_, "ResetTimestamps");

	state_.cmd.active()->vkCommandBuffer().resetQueryPool(static_cast<::vk::QueryPool>(cmd_.pool), cmd_.first, cmd_.count);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::WriteTimestampRCmd& cmd_) {
	v2Only(state_, "WriteTimestamp");

	state_.cmd.active()->vkCommandBuffer().writeTimestamp2(cmd_.stage, static_cast<::vk::QueryPool>(cmd_.pool), cmd_.index);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::BlitRCmd& cmd_) {
	if (state_.v2 == nullptr) {
		throw std::runtime_error("Blit needs a graph resolver");
	}

	const auto& resolver = state_.v2->resolver;
	// Blit regions take the view's aspects masked by the format, as copies do.
	const auto aspectOf = [&resolver](ref<const engine::render::graph::ResourceView> view_) {
		const auto aspect = engine::render::graph::aspectsOf(resolver.format(view_.handle), view_);
		if (not aspect) {
			throw std::runtime_error("blit aspect does not exist in the image format.");
		}

		return static_cast<::vk::ImageAspectFlags>(aspect);
	};
	// The view's first mip and layer; the far corner is that mip's extent.
	// shortcut: one layer per blit, upgrade when layered blits are needed.
	const auto layersOf = [&aspectOf](ref<const engine::render::graph::ResourceView> view_) {
		return ::vk::ImageSubresourceLayers { aspectOf(view_), view_.mips.first, view_.layers.first, 1u };
	};
	const auto corner = [&resolver](ref<const engine::render::graph::ResourceView> view_) {
		const auto extent = resolver.extent(view_.handle);
		const auto mip = [first = view_.mips.first](const u32 size_) { return static_cast<s32>(std::max(size_ >> first, 1u)); };
		return ::vk::Offset3D { mip(extent.width), mip(extent.height), mip(extent.depth) };
	};
	const auto region = ::vk::ImageBlit {
		layersOf(cmd_.src),
		std::array { ::vk::Offset3D {}, corner(cmd_.src) },
		layersOf(cmd_.dst),
		std::array { ::vk::Offset3D {}, corner(cmd_.dst) }
	};

	auto active = state_.cmd.active();
	assert(active.has_value());

	active->vkCommandBuffer().blitImage(
		static_cast<::vk::Image>(resolver.image(cmd_.src.handle)), ::vk::ImageLayout::eTransferSrcOptimal,
		static_cast<::vk::Image>(resolver.image(cmd_.dst.handle)), ::vk::ImageLayout::eTransferDstOptimal,
		region, ::vk::Filter::eLinear
	);
}

void VkRCmdTranslator::translate(ref<VkState> state_, const cmd::ScissorRCmd& cmd_) {
	auto active = state_.cmd.active();
	assert(active.has_value());
	active->vkCommandBuffer().setScissor(0u, cmd_.rect);
}

void VkRCmdTranslator::flush(ref<VkState> state_) {
	const auto bindSetZero = [&] {
		const auto point = bindPointOf(*state_.pipeline);
		if (not state_.setZero[point]) {
			auto active = state_.cmd.active();
			active->bindDescriptor(0u, static_cast<::vk::DescriptorSet>(state_.v2->device.bindless().set()));
			state_.setZero[point] = true;
		}
	};

	if (not state_.dirty) {
		::hg::assertrt(state_.pipeline != nullptr);
		// A lambda disturbs set 0 without dirtying the state; only that set is rebound, nothing is allocated.
		if (state_.pipeline->getBindingLayout().bindless) {
			bindSetZero();
		}

		return;
	}

	if (state_.pipeline == nullptr) {
		throw std::runtime_error("draw or dispatch without a bound pipeline.");
	}

	auto& target = *state_.v2;
	const auto& layout = state_.pipeline->getBindingLayout();

	constexpr auto maxGroups = 8uz;
	::hg::assertrt(layout.groups.size() <= maxGroups);

	auto layouts = std::array<VkDescriptorSetLayout, maxGroups> {};
	auto sets = std::array<VkDescriptorSet, maxGroups> {};
	for (auto g = 0uz; g < layout.groups.size(); ++g) {
		layouts[g] = static_cast<VkDescriptorSetLayout>(layout.groups[g].drvAux);
	}

	const auto groupCount = layout.groups.size();
	// Group 0 of a set-0 layout is the device's bindless set: nothing is allocated or written for it.
	const auto first = layout.bindless ? 1uz : 0uz;
	if (groupCount > first) {
		// Largest per-type descriptor count of any one set, so a fresh pool fits an array binding.
		auto demand = VkDescriptorDemand {};
		for (const auto& group : std::span { layout.groups.data() + first, groupCount - first }) {
			auto perSet = VkDescriptorDemand {};
			for (const auto& element : group.elements) {
				const auto type = element.type == BindType::eStorageBuffer ? 4uz : element.type == BindType::eTexture ? 0uz :
					element.type == BindType::eTextureSampler ? 1uz : element.type == BindType::eStorageImage ? 5uz : 3uz;
				perSet[type] += element.boundCount();
			}

			for (auto t = 0uz; t < demand.size(); ++t) {
				demand[t] = std::max(demand[t], perSet[t]);
			}
		}

		target.descriptors.allocate(
			std::span { layouts.data() + first, groupCount - first },
			std::span { sets.data() + first, groupCount - first },
			demand
		);
	}

	const auto& limits = target.device.limits();
	auto localWriter = VkDescriptorWriter {};
	auto& writer = target.writer != nullptr ? *target.writer : localWriter;
	// a previous flush on this retained writer may have been abandoned by a throw; its entries point at sets the retire already reset
	writer.discard();
	for (auto g = first; g < groupCount; ++g) {
		auto binding = 0u;
		for (const auto& element : layout.groups[g].elements) {
			const auto& id = element.id;
			const auto found = state_.find(id);
			if (found == nullptr) {
				throw std::runtime_error(
					std::format("No binding for symbol {} in pass '{}' at draw or dispatch.", id, target.passName)
				);
			}

			const auto set = sets[g];
			const auto at = binding++;
			using enum BindType;
			switch (element.type) {
				case eTexture:
				case eStorageImage: {
					const auto* view = std::get_if<engine::render::graph::ResourceView>(found);
					const auto* external = std::get_if<VkExternalImage>(found);
					if (view == nullptr && external == nullptr) {
						throw std::runtime_error(std::format("Symbol {} is not bound to an image.", id));
					}

					// shortcut: BindElement carries no BindClass, so any texture slot takes an external image; check the material class once it does (W16.1).
					if (external != nullptr && element.type != eTexture) {
						throw std::runtime_error(
							std::format("Symbol {} in pass '{}' is not a material texture; only sampled entries take an external image.", id, target.passName)
						);
					}

					const auto count = element.boundCount();
					const auto bound = external != nullptr ? external->natives.size() : view != nullptr ? 1uz : 0uz;
					if (bound < count) {
						throw std::runtime_error(
							std::format(
								"No binding for symbol {} in pass '{}' at draw or dispatch: the array binding has {} of {} views.",
								id, target.passName, bound, count
							)
						);
					}

					if (bound > count) {
						throw std::runtime_error(
							std::format("Symbol {} in pass '{}' has {} views bound for {} elements.", id, target.passName, bound, count)
						);
					}

					if (external != nullptr) {
						writer.images(
							set, at, external->natives, ::vk::ImageLayout::eShaderReadOnlyOptimal, ::vk::DescriptorType::eSampledImage
						);
						break;
					}

					writer.image(
						set, at, target.resolver.view(*view),
						element.type == eTexture ? ::vk::ImageLayout::eShaderReadOnlyOptimal : ::vk::ImageLayout::eGeneral,
						element.type == eTexture ? ::vk::DescriptorType::eSampledImage : ::vk::DescriptorType::eStorageImage
					);
					break;
				}
				case eTextureSampler: {
					const auto* desc = std::get_if<engine::graphics::SamplerDesc>(found);
					if (desc == nullptr) {
						throw std::runtime_error(std::format("Symbol {} is not bound to a sampler.", id));
					}

					writer.sampler(set, at, target.device.sampler(*desc), element.boundCount());
					break;
				}
				case eUniformBuffer:
				case eStorageBuffer: {
					const auto type = element.type == eUniformBuffer ? ::vk::DescriptorType::eUniformBuffer : ::vk::DescriptorType::eStorageBuffer;
					if (const auto* range = std::get_if<VkBufferRange>(found)) {
						// A whole-size bind resolves against the graph buffer size (resolver), so the limit check sees a real range.
						auto size = range->size;
						if (size == VK_WHOLE_SIZE) {
							const auto total = target.resolver.bufferSize(range->handle);
							if (total != 0uLL) { size = total - range->offset; }
						}

						const auto limit = element.type == eUniformBuffer ? limits.maxUniformBufferRange : limits.maxStorageBufferRange;
						if (size == VK_WHOLE_SIZE ? element.type == eUniformBuffer : size > limit) {
							throw std::runtime_error(std::format("Symbol {} binds a buffer range beyond the device limit.", id));
						}

						writer.buffer(set, at, range->buffer, range->offset, size, type);
					} else if (const auto* slice = std::get_if<VkUploadSlice>(found)) {
						writer.buffer(set, at, slice->buffer, slice->offset, slice->size, type);
					} else {
						throw std::runtime_error(std::format("Symbol {} is not bound to a buffer.", id));
					}
					break;
				}
			}
		}
	}

	writer.flush(target.device.vkDevice());

	auto active = state_.cmd.active();
	if (layout.bindless) {
		bindSetZero();
		for (auto g = 1uz; g < groupCount; ++g) {
			active->bindDescriptor(static_cast<u32>(g), static_cast<::vk::DescriptorSet>(sets[g]));
		}

	} else if (groupCount != 0uz) {
		state_.setZero[bindPointOf(*state_.pipeline)] = false;

		auto bound = std::array<::vk::DescriptorSet, maxGroups> {};
		for (auto g = 0uz; g < groupCount; ++g) {
			bound[g] = static_cast<::vk::DescriptorSet>(sets[g]);
		}

		active->bindDescriptor(std::span<const ::vk::DescriptorSet> { bound.data(), groupCount });
	}

	state_.dirty = false;
}

/**/

namespace {
	/** The srt-backed commands belong to the legacy `operator()` path; `record` has no table behind them. */
	template <typename State_>
	void legacyOnly(const State_& state_, const char* const name_) {
		if (state_.v2 != nullptr) {
			throw std::logic_error(std::format("{} is a legacy srt command and cannot be recorded through the v2 record path.", name_));
		}
	}

	/** The graph-handle commands need the v2 resolver; the legacy `operator()` path has none. */
	template <typename State_>
	void v2Only(const State_& state_, const char* const name_) {
		if (state_.v2 == nullptr) {
			throw std::logic_error(std::format("{} needs a graph resolver and can only be recorded through the v2 record path.", name_));
		}
	}

	// Same commit path as DrawDispatchRCmd; an empty layout yields no sets to bind
	template <typename State_>
	void commitBindings(ref<State_> state_) {
		auto active = state_.cmd.active();
		assert(active.has_value());
		assert(state_.srt.getActivePipeline() != nullptr);

		auto descriptorSets = Vector<_::VkDescriptorSet> {};
		const auto result = state_.srt.commit(descriptorSets);
		::hg::assertrt(result);

		if (not descriptorSets.empty()) {
			active->bindDescriptor(reinterpret_cast<ref<Vector<::vk::DescriptorSet>>>(descriptorSets));
		}
	}

	size_t bindPointOf(ref<const AccelerationPipeline> pipeline_) {
		return Cast<ComputePipeline>(std::addressof(pipeline_)) != nullptr ? 1uz : 0uz;
	}
}
