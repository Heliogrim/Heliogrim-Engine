#include <cstddef>

/**/

#include "ForwardMaterialPass.hpp"

#include "../Light/LightGrid.hpp"

import Engine.Accel.Lang;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render.Command;
import Engine.Graphics.Render.Predefined;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;

using namespace hg::engine::render::graph;
using namespace hg::engine;
using namespace hg;

EffectRef hg::engine::render::graph::makeBrdfMaterialEffect(const ShaderReaderRef reader_) {
	const auto vertexInputs = std::array {
		VertexInput { "vertex-position", 0u, static_cast<u32>(offsetof(graphics::vertex, position)) },
		VertexInput { "vertex-uv", 1u, static_cast<u32>(offsetof(graphics::vertex, uvm)) },
		VertexInput { "vertex-normal", 2u, static_cast<u32>(offsetof(graphics::vertex, normal)) }
	};
	constexpr auto fragment = "brdf.fs"sv;
	const auto reader = [&](const StringView name_) -> Opt<String> {
		return name_ == fragment ? SomeVal<String>(brdfFragmentSource().text()) : reader_(name_);
	};
	return makeStageEffect(reader, "brdf", "brdf/brdf.vs.asl", fragment, vertexInputs);
}

namespace {
	const auto materialImageIds = std::array {
		"mat-static-0"sv, "mat-static-1"sv, "mat-static-2"sv
	};
}

void ForwardMaterialPass::record(ref<PassContext> context_) {
	struct Camera {
		math::mat4 mvp;
		math::mat4 proj;
		math::mat4 view;
	};

	const auto camera = Camera { _inputs->projection * _inputs->view, _inputs->projection, _inputs->view };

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

	// Pipelines first: a material not ready this frame draws nothing; without any ready one the pass only clears its targets.
	// shortcut: more than 16 distinct materials in one pass spills to the heap, retain per-slot storage when scenes need it
	auto batches = InlineAutoArray<std::pair<EffectRef, nmpt<const accel::AccelerationPipeline>>, 16uL> {};
	for (const auto& draw : _inputs->draws) {
		if (draw.material == nullptr || std::ranges::contains(batches, draw.material, &decltype(batches)::value_type::first)) { continue; }

		batches.emplace_back(draw.material, context_.pipelineFor(draw.material));
	}

	const auto ready = std::ranges::any_of(batches, [](const auto& batch_) { return batch_.second != nullptr; });

	const auto colors = std::array {context_.attachment(whole(_color), vk::ImageLayout::eColorAttachmentOptimal)};
	const auto extent = context_.extent(_color);
	const auto lights = makeLightGridParams(
		_inputs->view,
		_inputs->projection,
		_inputs->lightInfo.lightCount,
		math::uivec2 { extent.x, extent.y },
		_lightGrid
	);
	context_.beginRendering(cmd::RenderingInfo {
		.colors = colors,
		.depth = context_.attachment(whole(_depth), vk::ImageLayout::eDepthAttachmentOptimal),
		.area = vk::Rect2D { { 0L, 0L }, { extent.x, extent.y } }
	});

	auto& commands = context_.commands();
	if (ready) {
		commands.bindData("view"sv, std::as_bytes(std::span { &camera, 1uz }));
		commands.bindData("shadows"sv, std::as_bytes(std::span { &_inputs->sunShadow, 1uz }));
		commands.bindData("light-grid"sv, std::as_bytes(std::span { &lights, 1uz }));
		for (const auto id : {
			     "brdf-lut-sampler"sv, "brdf-pref-sampler"sv, "brdf-irrad-sampler"sv, "shadow-dir-sampler"sv,
			     "mat-static-0-sampler"sv, "mat-static-1-sampler"sv, "mat-static-2-sampler"sv
		     }) {
			commands.bindSampler(id, sampler);
		}

		for (auto i = 0uz; i < _textures->views.size(); ++i) {
			const auto view = _textures->views[i] != 0uLL ? _textures->views[i] : _textures->fallbacks[i];
			if (view != 0uLL) {
				commands.bindMaterialImage(materialImageIds[i], view);
			}
		}
	}

	for (const auto& [material, pipeline] : batches) {
		if (pipeline == nullptr) { continue; }

		commands.bindPipeline(pipeline);
		for (const auto& draw : _inputs->draws) {
			if (draw.material != material) { continue; }

			commands.bindIndexBuffer(draw.indices);
			commands.bindVertexBuffer(draw.vertices);
			commands.drawStaticMeshIdx(1uL, draw.instance, draw.indexCount / 3uL, 0uL);
		}
	}

	commands.endRendering();
}
