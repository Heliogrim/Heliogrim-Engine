#include <cstddef>

#include "ReflowFragment.hpp"

#include <Engine.Graphics/vkinc.hpp>

import Engine.Accel.Effect;
import Engine.Accel.Lang;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

EffectRef hg::engine::render::graph::makeUiEffect(ref<const ShaderReader> reader_) {
	const std::array vertexInputs {
		VertexInput { "vertex-position", 0u, static_cast<u32>(offsetof(graphics::uivertex, position)) },
		VertexInput { "vertex-color", 1u, static_cast<u32>(offsetof(graphics::uivertex, color)), static_cast<s32>(vk::Format::eR8G8B8A8Unorm) },
		VertexInput { "vertex-uv", 2u, static_cast<u32>(offsetof(graphics::uivertex, uvm)) },
		VertexInput { "vertex-layer", 3u, static_cast<u32>(offsetof(graphics::uivertex, layer)), static_cast<s32>(vk::Format::eR8Unorm) }
	};
	return makeStageEffect(reader_, "ui", "ui/ui.vs.asl", "ui/ui.fs.asl", vertexInputs);
}

namespace {
	class UiPassBody final :
		public PassBody {
	public:
		UiPassBody(const ResourceHandle target_, EffectRef effect_, const nmpt<const UiInputs> inputs_, const bool alpha_) :
			_target(target_),
			_effect(std::move(effect_)),
			_inputs(inputs_),
			_alpha(alpha_) {}

	private:
		ResourceHandle _target;
		EffectRef _effect;
		nmpt<const UiInputs> _inputs;
		bool _alpha;

	public:
		void record(ref<PassContext> context_) override {
			struct Push {
				math::fvec2 translate;
				math::fvec2 scale;
			};

			// legacy `TextureSampler` defaults
			const auto sampler = graphics::SamplerDesc {
				.minFilter = vk::Filter::eLinear,
				.magFilter = vk::Filter::eLinear,
				.mipmapMode = vk::SamplerMipmapMode::eLinear,
				.addressU = vk::SamplerAddressMode::eRepeat,
				.addressV = vk::SamplerAddressMode::eRepeat,
				.addressW = vk::SamplerAddressMode::eClampToEdge,
				.maxAnisotropy = 16.F,
				.minLod = 0.F,
				.maxLod = VK_LOD_CLAMP_NONE,
				.border = vk::BorderColor::eFloatOpaqueBlack
			};

			const auto extent = context_.extent(_target);
			auto info = render::cmd::RenderingInfo {};
			info.colors.push_back(
				render::cmd::RenderingAttachment {
					whole(_target),
					vk::ImageLayout::eColorAttachmentOptimal,
					_alpha ? vk::AttachmentLoadOp::eLoad : vk::AttachmentLoadOp::eClear,
					vk::AttachmentStoreOp::eStore,
					vk::ClearValue { vk::ClearColorValue { 0.F, 0.F, 0.F, 1.F } }
				}
			);
			info.area = vk::Rect2D { { 0L, 0L }, { extent.x, extent.y } };
			context_.beginRendering(std::move(info));

			auto& commands = context_.commands();
			const auto& draws = _alpha ? _inputs->alpha : _inputs->opaque;
			const auto pipeline = draws.empty() || _inputs->vertices == nullptr || _inputs->indices == nullptr ?
				nullptr :
				context_.pipelineFor(_effect);
			if (pipeline != nullptr) {
				const Push push {
					math::fvec2 { -1.F, -1.F }, math::fvec2 { 2.F / static_cast<float>(extent.x), 2.F / static_cast<float>(extent.y) }
				};
				const auto image = accel::lang::SymbolId::from("ui-image"sv);
				commands.bindSampler(accel::lang::SymbolId::from("ui-image-sampler"sv), sampler);
				commands.bindPipeline(pipeline);
				commands.pushConstants(0uL, std::as_bytes(std::span { &push, 1uz }));
				commands.bindIndexBuffer(_inputs->indices);
				commands.bindVertexBuffer(_inputs->vertices);
				for (const auto& draw : draws) {
					const auto view = draw.imageView != 0uLL ? draw.imageView : _inputs->defaultImage;
					// a null view would write a null sampled-image descriptor
					::hg::assertrt(view != 0uLL);
					commands.bindMaterialImage(image, view);
					commands.scissor(draw.scissor);
					commands.drawStaticMeshIdx(1uL, 0uL, draw.indexCount / 3uL, draw.firstIndex / 3uL);
				}
			}

			commands.endRendering();
		}
	};
}

ReflowFragment::ReflowFragment(EffectRef effect_, const nmpt<const UiInputs> inputs_, const vk::Format format_) :
	_effect(std::move(effect_)),
	_inputs(inputs_),
	_format(format_) {
	if (_effect == nullptr || _inputs == nullptr) {
		throw std::invalid_argument("ReflowFragment requires an effect and ui inputs.");
	}
}

StringView ReflowFragment::name() const noexcept {
	return "reflow";
}

void ReflowFragment::declare(ref<BlockBuilder> builder_) const {
	builder_.provides(feature("editorUi"));

	const auto target = builder_.import(
		"target",
		ImageDesc {
			.format = _format,
			.extent = ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = {}, .scale = 1.F },
			.layers = 1uL,
			.mips = 1uL,
			.samples = vk::SampleCountFlagBits::e1,
			.clear = None,
			.cube = false
		},
		// shortcut: rests shader-read-only although RenderTarget asks ePresentSrcKHR for surfaces (GraphFrameDriver ignores FrameRequest::targetLayout); derive the resting state from the request before the editor presents graph frames under validation
		RestingState { vk::ImageLayout::eShaderReadOnlyOptimal, Access::eSampled }
	);

	// Reflow emits in paint order (children after parents, layers only through layouts), so no depth attachment.
	// `ui.fs.asl` still forwards an implicit depth for the legacy pass, so eAlways keeps the depth test off.
	const auto declarePass = [&](const StringView name_, const bool alpha_, accel::RasterState raster_) {
		auto pass = builder_.pass(
			name_,
			[target, effect = _effect, inputs = _inputs, alpha_] { return makeBody<UiPassBody>(target, effect, inputs, alpha_); }
		);
		pass.kind(PassKind::eGraphics).effect(_effect);
		pass.provides("ui-image");
		pass.provides("ui-image-sampler");
		pass.raster(std::move(raster_));
		pass.writes(target, Access::eColorWrite);
		pass.in(slot("ui"));
	};

	// 2D quads wind either way, so the default culling (eNone) stays
	declarePass("uiOpaque", false, accel::RasterState { .depthCompareOp = accel::DepthCompareOp::eAlways, .blend = {} });
	declarePass(
		"uiAlpha",
		true,
		accel::RasterState {
			.depthCompareOp = accel::DepthCompareOp::eAlways,
			.blend = {
				accel::AttachmentBlend {
					.enabled = true,
					.srcColor = accel::BlendFactor::eSrcAlpha,
					.dstColor = accel::BlendFactor::eOneMinusSrcAlpha,
					.colorOp = accel::BlendOp::eAdd,
					// legacy used Zero/Zero for alpha; One/OneMinusSrcAlpha keeps the target's coverage for a later composite
					.srcAlpha = accel::BlendFactor::eOne,
					.dstAlpha = accel::BlendFactor::eOneMinusSrcAlpha,
					.alphaOp = accel::BlendOp::eAdd,
					.writeMask = 0xFu
				}
			}
		}
	);
	builder_.slot(slot("present")).contributes(target);
}
