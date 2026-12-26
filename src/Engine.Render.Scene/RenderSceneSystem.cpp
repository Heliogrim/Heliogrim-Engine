module;

#include <cassert>

module Engine.Render.Scene;

import Engine.ACS;
import Engine.Core;
import Engine.Graphics;
import Engine.Graphics.Core;
import Engine.Graphics.Scene.Gpu;
import std;

using namespace hg::engine::render;
using namespace hg;

RenderSceneSystem::RenderSceneSystem() = default;

RenderSceneSystem::~RenderSceneSystem() noexcept = default;

void RenderSceneSystem::prepare() {

	assert(_sceneResourcePool == nullptr);

	auto graphics = engine::Graphics::get();
	_sceneResourcePool = make_uptr<graphics::SceneResourcePool>(graphics->getCurrentDevice());

	_sceneResourcePool->setup();

	_gpuSceneTables = make_uptr<graphics::scene::GpuSceneTables>(
		graphics->getCurrentDevice()->graphicsQueue()->retire(),
		graphics->getCurrentDevice(),
		graphics::scene::GpuSceneBudget {}
	);
}

void RenderSceneSystem::cleanup() {

	/* The models release their slots while the pool and the tables exist. */
	clear();

	if (_sceneResourcePool != nullptr) {
		_sceneResourcePool->destroy();
		_sceneResourcePool.reset();
	}

	if (_gpuSceneTables != nullptr) {
		// A frame in flight may still use the buffers.
		const auto retire = engine::Graphics::get()->getCurrentDevice()->graphicsQueue()->retire();
		retire->defer([tables = std::move(_gpuSceneTables)]() mutable { tables.reset(); });
	}
}

nmpt<engine::graphics::SceneResourcePool> RenderSceneSystem::getSceneResourcePool() const noexcept {
	return _sceneResourcePool.get();
}

nmpt<engine::graphics::scene::GpuSceneTables> RenderSceneSystem::getGpuSceneTables() const noexcept {
	return _gpuSceneTables.get();
}

nmpt<hg::engine::graphics::GeometryTables> RenderSceneSystem::getGeometryTables() const noexcept {
	const auto pool = engine::Graphics::get()->pool();
	return pool != nullptr ? std::addressof(pool->geometryTables()) : nullptr;
}

void RenderSceneSystem::broadcast(scene::SceneBroadcastFlags flags_) {}

void RenderSceneSystem::update(scene::SceneUpdateFlags flags_) {

	for (auto& storage : _storage.storageMap.values()) {
		storage.second->forEachMut(
			[this](ref<RenderSceneSystemModel> model_) {
				if (model_.markedAsDeleted()) {
					return;
				}

				model_.update(this);
			}
		);
	}

}

void RenderSceneSystem::postprocess(scene::ScenePostProcessFlags flags_) {
	for (auto& storage : _storage.storageMap.values()) {
		storage.second->remove(
			[](ref<const RenderSceneSystemModel> model_) {
				return model_.markedAsDeleted();
			}
		);
	}
}

ref<RenderSceneRegistry> RenderSceneSystem::getRegistry() noexcept {
	return _storage;
}

void RenderSceneSystem::add(const ptr<const MetaClass> meta_, std::span<const ptr<SceneComponent>> batch_) {

	for (const auto& mapping : _storage.mapping) {

		if (mapping.first != meta_) {
			continue;
		}

		auto* const storage = _storage.storageMap.at(mapping.second).get();
		for (auto* const src : batch_) {
			auto model = storage->add(src);
			model->create(this);
		}
	}

}

void RenderSceneSystem::remove(const ptr<const MetaClass> meta_, std::span<const ptr<const SceneComponent>> batch_) {

	// Warning: This is just a naive implementation with O^2 runtime complexity
	for (const auto& mapping : _storage.mapping) {
		if (mapping.first != meta_) {
			continue;
		}

		auto* const storage = _storage.storageMap.at(mapping.second).get();
		storage->forEachMut(
			[this, &batch_](ref<RenderSceneSystemModel> model_) {
				if (model_.markedAsDeleted()) {
					return;
				}

				if (std::ranges::contains(batch_, model_.owner().get())) {
					model_.destroy(this);
					model_.markAsDeleted();
				}
			}
		);
	}
}

void RenderSceneSystem::clear() {
	for (auto& storage : _storage.storageMap.values()) {
		storage.second->forEachMut(
			[this](auto& model_) {
				if (model_.markedAsDeleted()) {
					return;
				}

				model_.destroy(this);
				model_.markAsDeleted();
			}
		);
	}
}

void RenderSceneSystem::relocate(ref<const acs::RelocationTable> table_) {
	for (auto& storage : _storage.storageMap.values()) {
		storage.second->forEachMut([&table_](ref<RenderSceneSystemModel> model_) { model_.relocate(table_); });
	}
}
