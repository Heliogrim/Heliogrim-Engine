#include "VkPipelineCompiler.hpp"

#include <Engine.Common/__macro.hpp>

#include "SubgroupCheck.hpp"
#include "../VkApi.hpp"
#include "../Spec/EffectSpecification.hpp"

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Accel.Pass;
import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Core;
import Engine.Graphics;
import Engine.Graphics.Core;
import Engine.Logging;
import Engine.Reflect;

using namespace hg::engine::accel;
using namespace hg;

namespace {
	[[nodiscard]] vk::ShaderModule createModule(ref<const vk::Device> device_, const std::span<const u32> code_);
	[[nodiscard]] vk::DescriptorType descriptorTypeOf(const BindType type_) noexcept;
	[[nodiscard]] vk::ShaderStageFlagBits shaderStageOf(const StageFlagBits stage_) noexcept;
	[[nodiscard]] bool resolvePushConstants(ref<const PipelineArtifact> artifact_, ref<Vector<vk::PushConstantRange>> ranges_);
	/** Descriptor totals of the groups from first_ on: samplers, sampled images, storage images, uniform buffers, storage buffers. */
	[[nodiscard]] std::array<u64, 5uz> descriptorTotals(ref<const BindLayout> layout_, const size_t first_) noexcept;
	/** Whether every type total fits its set and stage limit, and their sum the resource limit. */
	[[nodiscard]] bool totalsFit(
		ref<const std::array<u64, 5uz>> total_,
		ref<const std::array<u64, 5uz>> setLimits_,
		ref<const std::array<u64, 5uz>> stageLimits_,
		const u64 maxResources_
	) noexcept;
	[[nodiscard]] bool checkBindlessTypes(ref<const PipelineArtifact> artifact_);
	[[nodiscard]] bool createLayouts(
		ref<const vk::Device> device_,
		ref<const vk::PhysicalDeviceLimits> limits_,
		ref<const vk::PhysicalDeviceVulkan12Properties> props12_,
		ref<const engine::graphics::BindlessSet> bindless_,
		ref<const PipelineArtifact> artifact_,
		ref<BindLayout> bindLayout_,
		ref<Vector<vk::DescriptorSetLayout>> setLayouts_,
		ref<vk::PipelineLayout> pipeLayout_
	);
}

VkPipelineCompiler::VkPipelineCompiler() = default;

VkPipelineCompiler::~VkPipelineCompiler() = default;

void VkPipelineCompiler::setPipelineCache(const _::VkPipelineCache cache_) noexcept {
	_cache = cache_;
}

smr<const AccelerationPipeline> VkPipelineCompiler::compile(
	cref<smr<const EffectSpecification>> specifications_,
	mref<smr<AccelerationPipeline>> source_,
	ref<const PipelineArtifact> artifact_,
	ptr<CreationFeedback> feedback_
) const {

	switch (source_->getMetaClass()->typeId().data) {
		case ::hg::refl::TypeId<VkComputePipeline>().data: {
			return linkVk(specifications_->getPassSpec<ComputePassSpecification>(), source_.into<VkComputePipeline>(), artifact_, feedback_);
		}
		case ::hg::refl::TypeId<VkGraphicsPipeline>().data: {
			return linkVk(specifications_->getPassSpec<GraphicsPassSpecification>(), source_.into<VkGraphicsPipeline>(), artifact_, feedback_);
		}
		case ::hg::refl::TypeId<VkMeshPipeline>().data: {
			return linkVk(specifications_->getPassSpec<MeshPassSpecification>(), source_.into<VkMeshPipeline>());
		}
		case ::hg::refl::TypeId<VkRaytracingPipeline>().data: {
			return linkVk(specifications_->getPassSpec<RaytracingPassSpecification>(), source_.into<VkRaytracingPipeline>());
		}
		default: {
			return nullptr;
		}
	}
}

Opt<String> VkPipelineCompiler::unsupported(ref<const PipelineArtifact> artifact_) const {
	const auto device = engine::Graphics::get()->getCurrentDevice();
	for (const auto& interface_ : artifact_.interfaces) {
		if (auto missing = missingSubgroupSupport(interface_, device->subgroupSupport())) {
			return missing;
		}
	}

	return None;
}

/** Stages are eAll and the maxDescriptorSet* limits cover the whole pipeline layout, so both are compared with the totals over every set. */
bool VkPipelineCompiler::fitsDescriptorLimits(ref<const vk::PhysicalDeviceLimits> limits_, ref<const BindLayout> layout_) noexcept {
	/* samplers, sampled images, storage images, uniform buffers, storage buffers */
	const auto setLimits = std::array<u64, 5uz> {
		limits_.maxDescriptorSetSamplers, limits_.maxDescriptorSetSampledImages, limits_.maxDescriptorSetStorageImages,
		limits_.maxDescriptorSetUniformBuffers, limits_.maxDescriptorSetStorageBuffers
	};
	const auto stageLimits = std::array<u64, 5uz> {
		limits_.maxPerStageDescriptorSamplers, limits_.maxPerStageDescriptorSampledImages, limits_.maxPerStageDescriptorStorageImages,
		limits_.maxPerStageDescriptorUniformBuffers, limits_.maxPerStageDescriptorStorageBuffers
	};

	/* set 0 of a bindless layout is clamped by BindlessSet against the update-after-bind limits */
	const auto total = descriptorTotals(layout_, layout_.bindless ? 1uz : 0uz);

	return totalsFit(total, setLimits, stageLimits, limits_.maxPerStageResources);
}

bool VkPipelineCompiler::fitsUpdateAfterBindLimits(
	ref<const vk::PhysicalDeviceVulkan12Properties> props_,
	ref<const BindLayout> layout_
) noexcept {

	if (not layout_.bindless) {
		return true;
	}

	const auto setLimits = std::array<u64, 5uz> {
		props_.maxDescriptorSetUpdateAfterBindSamplers, props_.maxDescriptorSetUpdateAfterBindSampledImages,
		props_.maxDescriptorSetUpdateAfterBindStorageImages, props_.maxDescriptorSetUpdateAfterBindUniformBuffers,
		props_.maxDescriptorSetUpdateAfterBindStorageBuffers
	};
	const auto stageLimits = std::array<u64, 5uz> {
		props_.maxPerStageDescriptorUpdateAfterBindSamplers, props_.maxPerStageDescriptorUpdateAfterBindSampledImages,
		props_.maxPerStageDescriptorUpdateAfterBindStorageImages, props_.maxPerStageDescriptorUpdateAfterBindUniformBuffers,
		props_.maxPerStageDescriptorUpdateAfterBindStorageBuffers
	};

	const auto total = descriptorTotals(layout_, 0uz);
	return totalsFit(total, setLimits, stageLimits, props_.maxPerStageUpdateAfterBindResources);
}

#pragma region Vk Compute Pipeline

smr<VkComputePipeline> VkPipelineCompiler::linkVk(
	mref<struct ComputePassSpecification> specification_,
	mref<smr<VkComputePipeline>> pass_,
	ref<const PipelineArtifact> artifact_,
	ptr<CreationFeedback> feedback_
) const {

	if (
		artifact_.stages.size() != 1uLL || artifact_.flags != Vector<StageFlagBits> { StageFlagBits::eCompute }
		|| artifact_.interfaces.size() != 1uLL || artifact_.kind != PipelineKind::eCompute
	) {
		IM_CORE_ERROR("Pipeline artifact is not a compute pipeline.");
		return nullptr;
	}

	const auto device = engine::Graphics::get()->getCurrentDevice();
	const auto props = device->vkPhysicalDevice().getProperties2<vk::PhysicalDeviceProperties2, vk::PhysicalDeviceVulkan12Properties>();
	const auto& limits = props.get<vk::PhysicalDeviceProperties2>().properties.limits;

	auto bindLayout = BindLayout {};
	auto setLayouts = Vector<vk::DescriptorSetLayout> {};
	auto pipeLayout = vk::PipelineLayout {};

	/* the layout is sorted and dense: the last set bounds the group count; reserving here keeps the push_back after the handles non-throwing */
	if (not artifact_.layout.empty()) {
		pass_->_vkDescLayouts.reserve(artifact_.layout.back().set + 1uLL);
	}

	if (not createLayouts(
		device->vkDevice(), limits, props.get<vk::PhysicalDeviceVulkan12Properties>(), device->bindless(),
		artifact_, bindLayout, setLayouts, pipeLayout
	)) {
		return nullptr;
	}

	auto vkModule = createModule(device->vkDevice(), artifact_.stages.front());
	if (not vkModule) {
		IM_CORE_ERROR("Vulkan rejected a shader module of the pipeline artifact.");
		for (const auto setLayout : setLayouts) {
			device->vkDevice().destroyDescriptorSetLayout(setLayout);
		}
		device->vkDevice().destroyPipelineLayout(pipeLayout);
		return nullptr;
	}

	auto pipelineFeedback = vk::PipelineCreationFeedback {};
	auto feedbackInfo = vk::PipelineCreationFeedbackCreateInfo {};
	feedbackInfo.pPipelineCreationFeedback = &pipelineFeedback;
	feedbackInfo.pipelineStageCreationFeedbackCount = 0uL;

	auto cpci = vk::ComputePipelineCreateInfo {};
	cpci.stage = vk::PipelineShaderStageCreateInfo {
		vk::PipelineShaderStageCreateFlags {}, vk::ShaderStageFlagBits::eCompute, vkModule, "main", nullptr
	};
	cpci.layout = pipeLayout;
	cpci.basePipelineHandle = nullptr;
	cpci.basePipelineIndex = -1L;
	cpci.pNext = &feedbackInfo;

	auto pipeline = vk::Pipeline {};
	auto result = vk::Result::eSuccess;
	try {
		const auto created = device->vkDevice().createComputePipeline(vk::PipelineCache { _cache }, cpci);
		pipeline = created.value;
		result = created.result;
	} catch (const vk::SystemError& error) {
		result = error.code() ? static_cast<vk::Result>(error.code().value()) : vk::Result::eErrorUnknown;
	}

	if (result != vk::Result::eSuccess) {
		Logger::error("Failed to build the compute pipeline from the pipeline artifact: {}", static_cast<s32>(result));
		if (pipeline) {
			device->vkDevice().destroyPipeline(pipeline);
		}
		device->vkDevice().destroyShaderModule(vkModule);
		for (const auto setLayout : setLayouts) {
			device->vkDevice().destroyDescriptorSetLayout(setLayout);
		}
		device->vkDevice().destroyPipelineLayout(pipeLayout);
		return nullptr;
	}

	device->vkDevice().destroyShaderModule(vkModule);

	if (feedback_ != nullptr && (pipelineFeedback.flags & vk::PipelineCreationFeedbackFlagBits::eValid)) {
		feedback_->valid = true;
		feedback_->micros = pipelineFeedback.duration / 1000uLL;
		feedback_->driverCacheHit = static_cast<bool>(
			pipelineFeedback.flags & vk::PipelineCreationFeedbackFlagBits::eApplicationPipelineCacheHit
		);
	}

	pass_->_vkPipeLayout = reinterpret_cast<_::VkComputePipelineLayout>(pipeLayout.operator VkPipelineLayout());
	pass_->_vkPipe = reinterpret_cast<_::VkComputePipeline>(pipeline.operator VkPipeline());

	for (const auto setLayout : setLayouts) {
		pass_->_vkDescLayouts.push_back(reinterpret_cast<_::VkDescriptorSetLayout>(setLayout.operator VkDescriptorSetLayout()));
	}

	pass_->setBindingLayout(std::move(bindLayout));

	return std::move(pass_);
}

#pragma endregion

#pragma region Vk Programmable Pipeline

smr<VkGraphicsPipeline> VkPipelineCompiler::linkVk(
	mref<GraphicsPassSpecification> specification_,
	mref<smr<VkGraphicsPipeline>> pass_,
	ref<const PipelineArtifact> artifact_,
	ptr<CreationFeedback> feedback_
) const {

	const auto stageCount = artifact_.stages.size();
	if (
		stageCount < 2uLL || stageCount > 5uLL || artifact_.flags.size() != stageCount || artifact_.interfaces.size() != stageCount
		|| artifact_.flags.front() != StageFlagBits::eVertex || artifact_.flags.back() != StageFlagBits::eFragment
	) {
		IM_CORE_ERROR("Pipeline artifact is not a graphics pipeline.");
		return nullptr;
	}

	const auto device = engine::Graphics::get()->getCurrentDevice();

	/**/

	vk::PipelineColorBlendStateCreateInfo pcbsci {};
	vk::PipelineDepthStencilStateCreateInfo pdssci {};
	vk::PipelineDynamicStateCreateInfo pdsci {};
	vk::PipelineInputAssemblyStateCreateInfo piasci {};
	vk::PipelineMultisampleStateCreateInfo pmsci {};
	vk::PipelineRasterizationStateCreateInfo prsci {};
	vk::PipelineTessellationStateCreateInfo ptsci {};
	vk::PipelineVertexInputStateCreateInfo pvisci {};
	vk::PipelineViewportStateCreateInfo pvsci {};

	Vector<vk::PipelineShaderStageCreateInfo> pssci {};

	vk::GraphicsPipelineCreateInfo gpci {};

	/**/

	gpci.pColorBlendState = &pcbsci;
	gpci.pDepthStencilState = &pdssci;
	gpci.pDynamicState = &pdsci;
	gpci.pInputAssemblyState = &piasci;
	gpci.pMultisampleState = &pmsci;
	gpci.pRasterizationState = &prsci;
	gpci.pTessellationState = &ptsci;
	gpci.pVertexInputState = &pvisci;
	gpci.pViewportState = &pvsci;

	gpci.layout = nullptr;
	gpci.renderPass = nullptr;

	/**/

	/* Resolve outputs */

	Vector<vk::PipelineColorBlendAttachmentState> colorBlendStates {};

	const auto& lastInterface = artifact_.interfaces.back();

	auto depthBind = DepthStencilBinds {};
	auto stencilBind = DepthStencilBinds {};
	for (const auto& entry : lastInterface.entries) {
		if (entry.id == "depth") {
			if (entry.input) {
				depthBind.depthLoad = true;

			} else {
				depthBind.depthStore = true;
			}
		} else if (entry.id == "stencil") {
			if (entry.input) {
				stencilBind.stencilLoad = true;

			} else {
				stencilBind.stencilStore = true;
			}
		}
	}

	u32 blendStateIdx = 0;
	for (const auto& entry : lastInterface.entries) {

		if (entry.input || entry.mode != lang::ir::BindMode::eForward || entry.id == "depth" || entry.id == "stencil") {
			continue;
		}

		vk::ColorComponentFlags ccf {};
		ccf |= vk::ColorComponentFlagBits::eR;
		ccf |= vk::ColorComponentFlagBits::eG;
		ccf |= vk::ColorComponentFlagBits::eB;
		ccf |= vk::ColorComponentFlagBits::eA;

		vk::PipelineColorBlendAttachmentState blend {
			VK_FALSE,
			vk::BlendFactor::eOne, vk::BlendFactor::eZero, vk::BlendOp::eAdd,
			vk::BlendFactor::eOne, vk::BlendFactor::eZero, vk::BlendOp::eAdd,
			ccf
		};

		if (
			specification_.blendState.size() > blendStateIdx &&
			not specification_.blendState[blendStateIdx].defaulted
		) {
			blend = specification_.blendState[blendStateIdx].vkState;
		}

		colorBlendStates.push_back(blend);
		++blendStateIdx;
	}

	pcbsci.logicOpEnable = VK_FALSE;
	pcbsci.logicOp = vk::LogicOp::eCopy;
	pcbsci.attachmentCount = static_cast<u32>(colorBlendStates.size());
	pcbsci.pAttachments = colorBlendStates.data();
	pcbsci.blendConstants = Array<float, 4> { 0.F, 0.F, 0.F, 0.F };

	/**/

	{
		pdssci.depthTestEnable = (depthBind.depthLoad || depthBind.depthStore) &&
			specification_.depthCompareOp != DepthCompareOp::eAlways;
		pdssci.depthWriteEnable = depthBind.depthStore && specification_.depthCompareOp != DepthCompareOp::eNever;
		pdssci.depthCompareOp = api::depthCompareOp(specification_.depthCompareOp);

		pdssci.depthBoundsTestEnable = VK_TRUE;
		pdssci.minDepthBounds = 0.F;
		pdssci.maxDepthBounds = 1.F;

		constexpr bool isFrontFaceCulled = false;
		constexpr bool isBackFaceCulled = false;

		pdssci.stencilTestEnable = stencilBind.stencilLoad || stencilBind.stencilStore;
		pdssci.front = vk::StencilOpState {
			isFrontFaceCulled ? vk::StencilOp::eKeep : api::stencilOp(specification_.stencilFailOp),
			isFrontFaceCulled ? vk::StencilOp::eKeep : api::stencilOp(specification_.stencilPassOp),
			isFrontFaceCulled ? vk::StencilOp::eKeep : api::stencilOp(specification_.stencilDepthFailOp),
			isFrontFaceCulled ? vk::CompareOp::eNever : api::stencilCompareOp(specification_.stencilCompareOp),
			isFrontFaceCulled ? 0uL : specification_.stencilCompareMask.to_ulong(),
			isFrontFaceCulled ? 0uL : specification_.stencilWriteMask.to_ulong(),
			{}
		};
		pdssci.back = vk::StencilOpState {
			isBackFaceCulled ? vk::StencilOp::eKeep : api::stencilOp(specification_.stencilFailOp),
			isBackFaceCulled ? vk::StencilOp::eKeep : api::stencilOp(specification_.stencilPassOp),
			isBackFaceCulled ? vk::StencilOp::eKeep : api::stencilOp(specification_.stencilDepthFailOp),
			isBackFaceCulled ? vk::CompareOp::eNever : api::stencilCompareOp(specification_.stencilCompareOp),
			isBackFaceCulled ? 0uL : specification_.stencilCompareMask.to_ulong(),
			isBackFaceCulled ? 0uL : specification_.stencilWriteMask.to_ulong(),
			{}
		};
	}

	/**/

	prsci.rasterizerDiscardEnable = FALSE;
	prsci.lineWidth = 1.F;
	prsci.depthClampEnable = VK_TRUE;

	prsci.polygonMode = api::polygonMode(specification_.faceMode);
	prsci.cullMode = api::cullMode(specification_.faceCulling);
	prsci.frontFace = api::frontFace(specification_.faceWinding);

	if (specification_.depthBias) {
		prsci.depthBiasEnable = VK_TRUE;
		prsci.depthBiasConstantFactor = specification_.depthBias.depthBiasConst;
		prsci.depthBiasSlopeFactor = specification_.depthBias.depthBiasSlope;
		prsci.depthBiasClamp = specification_.depthBias.depthBiasClamp;

	} else {
		prsci.depthBiasEnable = VK_FALSE;
		prsci.depthBiasConstantFactor = 0.F;
		prsci.depthBiasClamp = 0.F;
		prsci.depthBiasSlopeFactor = 0.F;
	}

	/**/

	Array<vk::DynamicState, 3uLL> dynamicStates {
		vk::DynamicState::eScissor,
		vk::DynamicState::eViewport,
		vk::DynamicState::eVertexInputBindingStride
	};

	/* the vertex stride is bound per draw from the VertexBufferView, only when a vertex binding exists (set below) */
	/* dynamicStateCount is set below, once the vertex bindings are known */
	pdsci.pDynamicStates = dynamicStates.data();

	/**/

	piasci.primitiveRestartEnable = VK_FALSE;
	piasci.topology = api::topology(specification_.primitiveTopology);

	/**/

	pmsci.rasterizationSamples = vk::SampleCountFlagBits::e1;
	pmsci.sampleShadingEnable = VK_FALSE;
	pmsci.minSampleShading = 1.F;
	pmsci.pSampleMask = nullptr;
	pmsci.alphaToCoverageEnable = VK_FALSE;
	pmsci.alphaToOneEnable = VK_FALSE;

	/**/

	const auto hasTessCtrl = std::ranges::contains(artifact_.flags, StageFlagBits::eTessellationCtrl);
	const auto hasTessEval = std::ranges::contains(artifact_.flags, StageFlagBits::eTessellationEval);

	ptsci.patchControlPoints = 0uL;

	if (not hasTessCtrl || not hasTessEval) {
		gpci.pTessellationState = nullptr;
	}

	/* Input Bindings */

	Vector<vk::VertexInputBindingDescription> vertexBindings {};
	Vector<vk::VertexInputAttributeDescription> vertexAttributes {};

	const auto& vertexInput = artifact_.vertexInput;
	for (const auto& attribute : vertexInput.attributes) {
		vertexAttributes.emplace_back(attribute.location, 0uL, static_cast<vk::Format>(attribute.format), attribute.offset);
	}

	/* the artifact comes from a user-writable file: keep hostile values from reaching the driver */
	const auto physical = device->vkPhysicalDevice();
	const auto props = physical.getProperties2<vk::PhysicalDeviceProperties2, vk::PhysicalDeviceVulkan12Properties>();
	const auto& limits = props.get<vk::PhysicalDeviceProperties2>().properties.limits;
	if (vertexInput.stride > limits.maxVertexInputBindingStride || vertexAttributes.size() > limits.maxVertexInputAttributes) {
		IM_CORE_ERROR("Pipeline artifact exceeds the vertex input limits of the device.");
		return nullptr;
	}

	for (const auto& attribute : vertexAttributes) {
		if (
			attribute.location >= limits.maxVertexInputAttributes ||
			not (physical.getFormatProperties(attribute.format).bufferFeatures & vk::FormatFeatureFlagBits::eVertexBuffer)
		) {
			IM_CORE_ERROR("Pipeline artifact has a vertex attribute the device cannot fetch.");
			return nullptr;
		}
	}

	for (const auto& range : artifact_.constants) {
		if (static_cast<u64>(range.offset) + range.size > limits.maxPushConstantsSize) {
			IM_CORE_ERROR("Pipeline artifact exceeds the push constant limit of the device.");
			return nullptr;
		}
	}

	if (not vertexAttributes.empty()) {
		vertexBindings.emplace_back(
			0uL,
			vertexInput.stride,
			vertexInput.rate == VertexRate::eInstance ? vk::VertexInputRate::eInstance : vk::VertexInputRate::eVertex
		);
	}

	/* the vertex stride is bound per draw from the VertexBufferView, only when a vertex binding exists */
	pdsci.dynamicStateCount = vertexBindings.empty() ? 2uL : 3uL;

	pvisci.vertexBindingDescriptionCount = static_cast<u32>(vertexBindings.size());
	pvisci.pVertexBindingDescriptions = vertexBindings.data();
	pvisci.vertexAttributeDescriptionCount = static_cast<u32>(vertexAttributes.size());
	pvisci.pVertexAttributeDescriptions = vertexAttributes.data();

	/* Viewport State */

	vk::Rect2D scissor {
		{ 0uL, 0uL },
		{ 0uL, 0uL }
	};
	vk::Viewport viewport {
		0.F, 0.F,
		0.F, 0.F,
		0.F, 1.F
	};

	pvsci.scissorCount = 1uL;
	pvsci.pScissors = &scissor;

	pvsci.viewportCount = 1uL;
	pvsci.pViewports = &viewport;

	/**/

	auto modules = Vector<vk::ShaderModule> {};
	const auto destroyModules = [&]() {
		for (const auto vkModule : modules) {
			device->vkDevice().destroyShaderModule(vkModule);
		}

		modules.clear();
	};

	auto bindLayout = BindLayout {};
	auto bindLayouts = Vector<_::VkDescriptorSetLayout> {};
	auto setLayouts = Vector<vk::DescriptorSetLayout> {};
	auto pipeLayout = vk::PipelineLayout {};

	const auto destroyLayouts = [&]() {
		for (const auto setLayout : setLayouts) {
			device->vkDevice().destroyDescriptorSetLayout(setLayout);
		}

		setLayouts.clear();
	};

	const auto cleanup = [&]() {
		destroyModules();
		destroyLayouts();
		if (pipeLayout) {
			device->vkDevice().destroyPipelineLayout(pipeLayout);
		}
	};

	// shortcut: only vk::SystemError is caught, so bad_alloc leaks modules and layouts, use a scope guard when allocation failure must be survivable
	auto pipeline = vk::Pipeline {};
	try {

		for (size_t idx = 0uLL; idx < stageCount; ++idx) {

			const auto vkModule = createModule(device->vkDevice(), artifact_.stages[idx]);
			if (not vkModule) {
				IM_CORE_ERROR("Vulkan rejected a shader module of the pipeline artifact.");
				destroyModules();
				return nullptr;
			}

			modules.push_back(vkModule);

			pssci.push_back(
				vk::PipelineShaderStageCreateInfo {
					vk::PipelineShaderStageCreateFlags {},
					shaderStageOf(artifact_.flags[idx]),
					vkModule,
					"main",
					nullptr
				}
			);
		}

		gpci.stageCount = static_cast<u32>(pssci.size());
		gpci.pStages = pssci.data();

		/**/

		if (not createLayouts(
			device->vkDevice(), limits, props.get<vk::PhysicalDeviceVulkan12Properties>(), device->bindless(),
			artifact_, bindLayout, setLayouts, pipeLayout
		)) {
			destroyModules();
			return nullptr;
		}

		for (const auto setLayout : setLayouts) {
			bindLayouts.push_back(reinterpret_cast<_::VkDescriptorSetLayout>(setLayout.operator VkDescriptorSetLayout()));
		}

		gpci.layout = pipeLayout;

		/**/

		auto prci = vk::PipelineRenderingCreateInfo {};
		if (specification_.rendering.has_value()) {
			const auto& rendering = *specification_.rendering;
			// VUID-vkCmdDraw-colorAttachmentCount-06179 / VUID-VkGraphicsPipelineCreateInfo-renderPass-06055: blend states match the colour formats
			if (
				rendering.colorFormats.size() != colorBlendStates.size()
				|| (pdssci.depthTestEnable && rendering.depthFormat == vk::Format::eUndefined)
				|| (pdssci.stencilTestEnable && rendering.stencilFormat == vk::Format::eUndefined)
				|| (
					rendering.depthFormat != vk::Format::eUndefined && rendering.stencilFormat != vk::Format::eUndefined
					&& rendering.depthFormat != rendering.stencilFormat
				)
			) {
				IM_CORE_ERROR("Pipeline artifact does not fit the rendering formats of the specification.");
				cleanup();
				return nullptr;
			}

			prci.viewMask = rendering.viewMask;
			prci.colorAttachmentCount = static_cast<u32>(rendering.colorFormats.size());
			prci.pColorAttachmentFormats = rendering.colorFormats.data();
			prci.depthAttachmentFormat = rendering.depthFormat;
			prci.stencilAttachmentFormat = rendering.stencilFormat;
			pmsci.rasterizationSamples = rendering.samples;
			gpci.pNext = &prci;
			gpci.renderPass = nullptr;

		} else {
			if (specification_.pass == nullptr || not IsType<VkGraphicsPass>(*specification_.pass)) {
				IM_CORE_ERROR("Pipeline specification has neither rendering formats nor a graphics render pass.");
				cleanup();
				return nullptr;
			}

			const auto* const gp = Cast<VkGraphicsPass>(specification_.pass.get());
			if (gp->_vkGraphicsPass == nullptr) {
				IM_CORE_ERROR("Pipeline specification references an uninitialized render pass.");
				cleanup();
				return nullptr;
			}

			gpci.renderPass = reinterpret_cast<const vk::RenderPass&>(gp->_vkGraphicsPass);
		}

		// chained last, after the optional rendering info, so both branches carry it
		auto pipelineFeedback = vk::PipelineCreationFeedback {};
		auto feedbackInfo = vk::PipelineCreationFeedbackCreateInfo {};
		feedbackInfo.pPipelineCreationFeedback = &pipelineFeedback;
		feedbackInfo.pipelineStageCreationFeedbackCount = 0uL;
		feedbackInfo.pNext = gpci.pNext;
		gpci.pNext = &feedbackInfo;

		/**/

		gpci.basePipelineHandle = nullptr;
		gpci.basePipelineIndex = -1L;

		pipeline = device->vkDevice().createGraphicsPipeline(vk::PipelineCache { _cache }, gpci).value;

		if (feedback_ != nullptr && (pipelineFeedback.flags & vk::PipelineCreationFeedbackFlagBits::eValid)) {
			feedback_->valid = true;
			feedback_->micros = pipelineFeedback.duration / 1000uLL;
			feedback_->driverCacheHit = static_cast<bool>(
				pipelineFeedback.flags & vk::PipelineCreationFeedbackFlagBits::eApplicationPipelineCacheHit
			);
		}

	} catch (const vk::SystemError& error) {
		Logger::error("Failed to build the graphics pipeline from the pipeline artifact: {}", error.what());
		cleanup();
		return nullptr;
	}

	destroyModules();

	/**/

	pass_->setVkPipeLayout(
		std::move(reinterpret_cast<_::VkGraphicsPipelineLayout>(gpci.layout.operator VkPipelineLayout()))
	);
	pass_->setVkPipe(std::move(reinterpret_cast<_::VkGraphicsPipeline>(pipeline.operator VkPipeline())));

	pass_->setBindingLayout(std::move(bindLayout));

	// Warning: Temporary
	pass_->_vkDescLayouts = std::move(bindLayouts);

	return std::move(pass_);
}

#pragma endregion

#pragma region Vk Mesh Pipeline

smr<VkMeshPipeline> VkPipelineCompiler::linkVk(
	mref<struct MeshPassSpecification> specification_,
	mref<smr<VkMeshPipeline>> pass_
) const {
	return std::move(pass_);
}

#pragma endregion

#pragma region Vk Raytracing Pipeline

smr<VkRaytracingPipeline> VkPipelineCompiler::linkVk(
	mref<struct RaytracingPassSpecification> specification_,
	mref<smr<VkRaytracingPipeline>> pass_
) const {
	return std::move(pass_);
}

#pragma endregion

/**/

namespace {
	[[nodiscard]] vk::ShaderModule createModule(ref<const vk::Device> device_, const std::span<const u32> code_) {
		const vk::ShaderModuleCreateInfo smci { vk::ShaderModuleCreateFlags {}, code_.size_bytes(), code_.data(), nullptr };
		auto vkModule = vk::ShaderModule {};
		if (device_.createShaderModule(&smci, nullptr, &vkModule) != vk::Result::eSuccess) {
			return nullptr;
		}

		return vkModule;
	}

	[[nodiscard]] vk::DescriptorType descriptorTypeOf(const BindType type_) noexcept {
		switch (type_) {
			case BindType::eStorageBuffer: return vk::DescriptorType::eStorageBuffer;
			case BindType::eTexture: return vk::DescriptorType::eSampledImage;
			case BindType::eTextureSampler: return vk::DescriptorType::eSampler;
			case BindType::eStorageImage: return vk::DescriptorType::eStorageImage;
			default: return vk::DescriptorType::eUniformBuffer;
		}
	}

	[[nodiscard]] vk::ShaderStageFlagBits shaderStageOf(const StageFlagBits stage_) noexcept {
		switch (stage_) {
			case StageFlagBits::eVertex: return vk::ShaderStageFlagBits::eVertex;
			case StageFlagBits::eTessellationCtrl: return vk::ShaderStageFlagBits::eTessellationControl;
			case StageFlagBits::eTessellationEval: return vk::ShaderStageFlagBits::eTessellationEvaluation;
			case StageFlagBits::eGeometry: return vk::ShaderStageFlagBits::eGeometry;
			case StageFlagBits::eFragment: return vk::ShaderStageFlagBits::eFragment;
			case StageFlagBits::eCompute: return vk::ShaderStageFlagBits::eCompute;
			default: return vk::ShaderStageFlagBits::eAll;
		}
	}

	/** An empty stage mask is an invalid push-constant range; false then. */
	[[nodiscard]] bool resolvePushConstants(ref<const PipelineArtifact> artifact_, ref<Vector<vk::PushConstantRange>> ranges_) {
		for (const auto& constant : artifact_.constants) {
			auto vkShaderStages = vk::ShaderStageFlags {};
			for (const auto bit : {
				StageFlagBits::eVertex, StageFlagBits::eFragment, StageFlagBits::eCompute, StageFlagBits::eGeometry,
				StageFlagBits::eTessellationCtrl, StageFlagBits::eTessellationEval
			}) {
				if (constant.stages & bit) {
					vkShaderStages |= shaderStageOf(bit);
				}
			}

			if (vkShaderStages == vk::ShaderStageFlags {}) {
				return false;
			}

			ranges_.emplace_back(vkShaderStages, constant.offset, constant.size);
		}

		return true;
	}

	std::array<u64, 5uz> descriptorTotals(ref<const BindLayout> layout_, const size_t first_) noexcept {
		auto total = std::array<u64, 5uz> {};
		for (auto idx = first_; idx < layout_.groups.size(); ++idx) {
			for (const auto& element : layout_.groups[idx].elements) {
				const auto at = [&] {
					switch (element.type) {
						case BindType::eStorageBuffer: return 4uz;
						case BindType::eTexture: return 1uz;
						case BindType::eTextureSampler: return 0uz;
						case BindType::eStorageImage: return 2uz;
						default: return 3uz;
					}
				}();

				total[at] += element.boundCount();
			}
		}

		return total;
	}

	bool totalsFit(
		ref<const std::array<u64, 5uz>> total_,
		ref<const std::array<u64, 5uz>> setLimits_,
		ref<const std::array<u64, 5uz>> stageLimits_,
		const u64 maxResources_
	) noexcept {

		auto resources = u64 { 0uLL };
		for (auto t = 0uz; t < total_.size(); ++t) {
			if (total_[t] > setLimits_[t] || total_[t] > stageLimits_[t]) {
				return false;
			}

			resources += total_[t];
		}

		return resources <= maxResources_;
	}

	/** The class and dimension of a bindless id are fixed by BindlessSet, whatever the shader declares. */
	bool checkBindlessTypes(ref<const PipelineArtifact> artifact_) {
		for (const auto& desc : artifact_.interfaces) {
			for (const auto& entry : desc.entries) {
				const auto binding = lang::ir::bindlessBinding(entry.id);
				if (entry.mode == lang::ir::BindMode::eForward || not binding.has_value()) {
					continue;
				}

				const auto sampler = *binding == lang::ir::bindlessIds.size() - 1uz;
				const auto expected = lang::ir::bindlessIds[*binding].substr(sizeof("bindless.") - 1uz);
				// couples describeType's spelling (Parser.cpp texture and sampler type names) to the suffixes of bindlessIds
				const auto typeName = StringView { entry.typeName };
				if (entry.cls != (sampler ? lang::ir::BindClass::eSampler : lang::ir::BindClass::eTexture) ||
					typeName.substr(0uz, typeName.find('[')) != expected) {
					Logger::error("Pipeline artifact: binding '{}' is a bindless binding of class {}.", entry.id, expected);
					return false;
				}
			}
		}

		return true;
	}

	// shortcut: stored layout/push/interfaces are not checked against the SPIR-V decorations (needs reflection), mismatch is UB in the driver; upgrade with the follow-up reflection check
	/** Fills the bind layout from the artifact and creates the set layouts and the pipeline layout; on false nothing is left alive. */
	[[nodiscard]] bool createLayouts(
		ref<const vk::Device> device_,
		ref<const vk::PhysicalDeviceLimits> limits_,
		ref<const vk::PhysicalDeviceVulkan12Properties> props12_,
		ref<const engine::graphics::BindlessSet> bindless_,
		ref<const PipelineArtifact> artifact_,
		ref<BindLayout> bindLayout_,
		ref<Vector<vk::DescriptorSetLayout>> setLayouts_,
		ref<vk::PipelineLayout> pipeLayout_
	) {
		if (not checkBindlessTypes(artifact_)) {
			return false;
		}

		/* the artifact's layout is sorted by (set, binding) and dense (isValidArtifact); it is the single source of the bind layout */
		/* isValidArtifact, run before every compile, keeps bindless ids at their reserved set-0 binding and nothing else in that set */
		for (const auto& entry : artifact_.layout) {
			if (bindLayout_.groups.size() <= entry.set) {
				bindLayout_.groups.resize(entry.set + 1uLL);
			}

			bindLayout_.groups[entry.set].elements.push_back(
				BindElement { entry.id, entry.type, entry.count }
			);

			bindLayout_.bindless |= lang::ir::bindlessBinding(entry.id).has_value();
		}

		bindLayout_.constants = artifact_.constants;
		if (bindLayout_.bindless) {
			/* set 0 is the whole BindlessSet, whichever of its ids the shaders name */
			const auto& bounds = bindless_.bounds();

			auto& elements = bindLayout_.groups.front().elements;
			elements.clear();
			static_assert(lang::ir::bindlessIds.size() == engine::graphics::BindlessSet::classCount);
			for (auto idx = 0uz; idx < engine::graphics::BindlessSet::classCount; ++idx) {
				const auto cls = static_cast<engine::graphics::BindlessClass>(idx);
				const auto type = cls == engine::graphics::BindlessClass::eSampler ? BindType::eTextureSampler : BindType::eTexture;
				elements.push_back(BindElement { String { lang::ir::bindlessIds[idx] }, type, bounds.boundOf(cls) });
			}

			for (const auto& constant : artifact_.constants) {
				const auto end = u64 { constant.offset } + constant.size;
				if (end > gpuDrivenPushSize) {
					IM_CORE_ERRORF("Pipeline artifact pushes {} bytes, a bindless layout holds {}.", end, gpuDrivenPushSize);
					return false;
				}
			}

			bindLayout_.constants = { PushConstant { StageFlagBits::eAll, 0uL, gpuDrivenPushSize } };
		}

		if (bindLayout_.groups.size() > limits_.maxBoundDescriptorSets) {
			IM_CORE_ERROR("Pipeline artifact exceeds the descriptor set limit of the device.");
			return false;
		}

		if (not VkPipelineCompiler::fitsDescriptorLimits(limits_, bindLayout_) ||
			not VkPipelineCompiler::fitsUpdateAfterBindLimits(props12_, bindLayout_)) {
			IM_CORE_ERROR("Pipeline artifact exceeds the descriptor count limits of the device.");
			return false;
		}

		/* reserved before the first handle so the push_back below cannot throw bad_alloc past a created layout */
		setLayouts_.reserve(bindLayout_.groups.size());

		/* the borrowed BindlessSet layout goes into handles only, never into setLayouts_, which the destroy paths free */
		auto handles = Vector<vk::DescriptorSetLayout> {};
		handles.reserve(bindLayout_.groups.size());
		if (bindLayout_.bindless) {
			handles.push_back(bindless_.layout());
		}

		const auto destroyAll = [&]() {
			for (const auto setLayout : setLayouts_) {
				device_.destroyDescriptorSetLayout(setLayout);
			}

			setLayouts_.clear();
			if (pipeLayout_) {
				device_.destroyPipelineLayout(pipeLayout_);
				pipeLayout_ = nullptr;
			}
		};

		try {
			for (auto idx = handles.size(); idx < bindLayout_.groups.size(); ++idx) {

				const auto& group = bindLayout_.groups[idx];
				auto vkBindings = Vector<vk::DescriptorSetLayoutBinding> {};
				for (const auto& element : group.elements) {
					vkBindings.emplace_back(
						static_cast<u32>(vkBindings.size()),
						descriptorTypeOf(element.type),
						element.boundCount(),
						vk::ShaderStageFlagBits::eAll,
						nullptr
					);
				}

				auto dslci = vk::DescriptorSetLayoutCreateInfo {};
				dslci.setBindings(vkBindings);
				setLayouts_.push_back(device_.createDescriptorSetLayout(dslci));
				handles.push_back(setLayouts_.back());
			}

			auto pushConstants = Vector<vk::PushConstantRange> {};
			if (bindLayout_.bindless) {
				pushConstants.emplace_back(vk::ShaderStageFlagBits::eAll, 0uL, gpuDrivenPushSize);

			} else if (not resolvePushConstants(artifact_, pushConstants)) {
				IM_CORE_ERROR("Pipeline artifact has a push constant range without stages.");
				destroyAll();
				return false;
			}

			auto plci = vk::PipelineLayoutCreateInfo {};
			plci.setLayoutCount = static_cast<u32>(handles.size());
			plci.pSetLayouts = handles.data();
			plci.pushConstantRangeCount = static_cast<u32>(pushConstants.size());
			plci.pPushConstantRanges = pushConstants.data();
			pipeLayout_ = device_.createPipelineLayout(plci);

		} catch (const vk::SystemError& error) {
			Logger::error("Failed to create the pipeline layouts of the pipeline artifact: {}", error.what());
			destroyAll();
			return false;
		}

		for (auto idx = 0uz; idx < handles.size(); ++idx) {
			bindLayout_.groups[idx].drvAux = handles[idx].operator VkDescriptorSetLayout();
		}

		return true;
	}
}
