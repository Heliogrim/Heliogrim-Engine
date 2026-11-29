#include "SceneView.hpp"

#include "SceneShape.hpp"
#include "../Depth/DepthBlock.hpp"
#include "../Material/ForwardMaterialBlock.hpp"
#include "../Present/EndBlock.hpp"
#include "../Shadow/DirectionalShadowBlock.hpp"
#include "../Shadow/DirectionalShadowPass.hpp"
#include "../Sky/SkyBlock.hpp"
#include "../Sky/SkyPass.hpp"

import Engine.Asserts;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Loader;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Renderer;
import Engine.Graphics.Scene;
import Engine.Graphics.Scene.Model;
import Engine.Render.Scene;
import Engine.Resource;
import std;

using namespace hg::engine::render::graph;
using namespace hg;
using namespace std::string_view_literals;

namespace {
	constexpr auto viewportColorFormat = vk::Format::eR16G16B16A16Sfloat;
}

nmpt<const SceneInputs> SceneViewSource::inputs() const noexcept {
	return &_inputs;
}

nmpt<const SkyShape> SceneViewSource::skyShape() const noexcept {
	return &_sky;
}

void SceneViewSource::fill(ref<const graphics::scene::SceneView> view_, ref<ImportMap> imports_, ref<Settings> settings_) {
	SceneViewFrame frame {};
	frame.inputs.view = view_.getViewMatrix();
	frame.inputs.projection = view_.getProjectionMatrix();
	frame.inputs.instanceCount = 0uL;
	frame.sky = _sky;

	const auto system = view_.getRenderSceneSystem();
	if (system == nullptr) {
		fill(std::move(frame), imports_, settings_);
		return;
	}

	auto& registry = system->getRegistry();
	// shortcut: a scene without a directional light keeps a zero lightDirection (unlit), seed a default sun once scenes may omit one
	registry.forEach<graphics::scene::DirectionalLightModel>(
		[&frame](const graphics::scene::DirectionalLightModel& model_) { frame.inputs.lightDirection = model_.getLightDirection(); }
	);

	// shortcut: geometry guards are released right after reading the buffer views, safe while meshes stay resident; hold the guards per frame once meshes stream out
	Vector<std::pair<graphics::VertexBufferView, graphics::IndexBufferView>> buffers {};
	Vector<std::pair<u32, EffectRef>> instances {};
	registry.forEach<graphics::scene::StaticGeometryModel>(
		[&](const graphics::scene::StaticGeometryModel& model_) {
			const auto& geometry = model_.geometryResource();
			const auto material = model_.material(0uL);
			if (geometry == nullptr || material == nullptr) {
				return;
			}

			auto materialGuard = material->acquire(resource::ResourceUsageFlag::eRead);
			const auto& effects = materialGuard->getPrototype()->getMaterialEffects();
			if (effects.empty()) {
				return;
			}

			auto guard = geometry->acquire(resource::ResourceUsageFlag::eRead);
			const auto& vertices = guard->vertices();
			const auto& indices = guard->indices();
			// shortcut: static vertex stride and u32 indices are fixed, take both from the geometry once it carries a layout (stride OWNER item, StageIr.cpp:526)
			buffers.push_back(
				{
					graphics::VertexBufferView {
						.stride = sizeof(graphics::vertex),
						.size = static_cast<streamsize>(vertices->size()),
						.offset = static_cast<streamoff>(vertices->offset()),
						.buffer = vertices->owner().vkBuffer()
					},
					graphics::IndexBufferView {
						.vertexIndexType = graphics::VertexIndexType::eU32,
						.size = static_cast<streamsize>(indices->size()),
						.offset = static_cast<streamoff>(indices->offset()),
						.buffer = indices->owner().vkBuffer()
					}
				}
			);
			instances.push_back({ static_cast<u32>(model_._sceneInstanceIndex), effects.front().effect });
		}
	);

	_buffers = std::move(buffers);
	for (auto index = 0uz; index < _buffers.size(); ++index) {
		const auto& [vertices, indices] = _buffers[index];
		const auto& [instance, effect] = instances[index];
		frame.inputs.draws.push_back(
			SceneDraw { &vertices, &indices, static_cast<u32>(static_cast<u64>(indices.size) / sizeof(u32)), instance, effect }
		);
		frame.inputs.instanceCount = std::max<u32>(frame.inputs.instanceCount, instance + 1u);
	}

	const auto pool = system->getSceneResourcePool();
	const auto buffer = [](const vk::Buffer buffer_, const u64 size_) {
		return ImportedResource { DeviceResource { .image = vk::Image {}, .buffer = buffer_, .size = size_ }, 1uLL };
	};
	const auto instancePool = pool->staticInstancePool.getPoolView();
	const auto lightPool = pool->lightSourcePool.getPoolView();
	const auto shadowPool = pool->shadowSourcePool.getPoolView();
	frame.imports.emplace("sceneInstances", buffer(instancePool->vkBuffer(), instancePool->memorySize()));
	frame.imports.emplace("sceneLights", buffer(lightPool->vkBuffer(), lightPool->memorySize()));
	frame.imports.emplace("sceneLightInfo", buffer(pool->sceneLightInfoBuffer.buffer, pool->sceneLightInfoBuffer.size));
	frame.imports.emplace("sceneShadows", buffer(shadowPool->buffer, shadowPool->size));

	// shortcut: the sky cube is not resolved from the SkyboxModel material yet, so `skyEnvironment` stays unimported and `_sky` undefined; resolve it when the editor selects this renderer
	fill(std::move(frame), imports_, settings_);
}

void SceneViewSource::fill(mref<SceneViewFrame> frame_, ref<ImportMap> imports_, ref<Settings> settings_) {
	_inputs = std::move(frame_.inputs);
	_sky = frame_.sky;
	for (auto&& [name, resource] : frame_.imports) {
		imports_.insert_or_assign(name, resource);
	}

	settings_.hash = (static_cast<u64>(_sky.format) << 40uLL) ^ (static_cast<u64>(_sky.edge) << 8uLL) ^ _sky.mips;
}
