#include "StaticGeometryModel.hpp"

#include <Engine.Common/__macro.hpp>

import Engine.ACS;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Core;
import Engine.Graphics;
import Engine.Graphics.Components;
import Engine.Graphics.Loader;
import Engine.Graphics.Scene.Gpu;
import Engine.Reflect;
import Engine.Render.Scene;
import Engine.Resource;

using namespace hg::engine::graphics::scene;
using namespace hg;

StaticGeometryModel::StaticGeometryModel(const ptr<SceneComponent> owner_) :
	InheritMeta(owner_),
	_sceneInstanceIndex(~0uL) {}

StaticGeometryModel::~StaticGeometryModel() {
	tidy();
}

void StaticGeometryModel::tidy() {}

void StaticGeometryModel::create(const ptr<render::RenderSceneSystem> system_) {

	auto origin = Cast<StaticGeometryComponent>(owner());
	const auto srp = system_->getSceneResourcePool();

	/**
	 *
	 */
	::hg::assertrt(origin->getStaticGeometry().isValid());
	_staticGeometryAsset = std::addressof(*origin->getStaticGeometry().getAssetRef());
	_staticGeometryResource = engine::ResourceManager::get()->loader().
		load(_staticGeometryAsset, nullptr).
		into<StaticGeometryResource>();

	/**
	 *
	 */
	for (const auto& material : origin->getInstanceMaterials()) {
		::hg::assertrt(material != None && material->isValid());

		const auto& request = *material->getAssetRef();
		auto resource = engine::ResourceManager::get()->loader().load<assets::GraphicsMaterial, MaterialResource>(
			std::addressof(request),
			{}
		);

		_materials.push_back(resource);
	}

	/**/

	auto result = srp->staticInstancePool.acquire();
	_sceneInstanceIndex = result.instanceIndex;

	/**/

	const auto transform = _owner->getUniverseMatrix();

	srp->staticInstancePool.write(_sceneInstanceIndex, transform);

	writeGpuInstance(system_);
}

void StaticGeometryModel::update(const ptr<render::RenderSceneSystem> system_) {

	auto origin = Cast<StaticGeometryComponent>(owner());
	const auto srp = system_->getSceneResourcePool();

	/* Geometry Changes */

	{
		const auto& outerHandle = origin->getStaticGeometry();
		const auto inner = _staticGeometryAsset->getAssetGuid();

		if (outerHandle != inner) {

			::hg::assertrt(outerHandle.isValid()/* TODO: */);

			_staticGeometryAsset = std::addressof(*outerHandle.getAssetRef());
			_staticGeometryResource = engine::ResourceManager::get()->loader().load(
				_staticGeometryAsset,
				nullptr
			).into<StaticGeometryResource>();

		}
	}

	/* Material Changes */

	const auto count = origin->getInstanceMaterials().size();
	for (u32 matIdx = 0; matIdx < count; ++matIdx) {

		const auto& outerHandle = origin->getInstanceMaterials()[matIdx];
		const auto& inner = _materials[matIdx];

		if (inner->getAssociation() == nullptr) {
			continue;
		}

		// TODO: Check whether pointer comparison is actually safe, or whether should use guid compare
		const auto* outerAssetPtr = std::addressof(*outerHandle->getAssetRef());
		if (inner->getAssociation() != outerAssetPtr) {

			_materials[matIdx] = engine::ResourceManager::get()->loader().load<
				assets::GraphicsMaterial, MaterialResource
			>(
				std::move(outerAssetPtr),
				{}
			);

		}
	}

	/* Transform Changes */

	srp->staticInstancePool.write(_sceneInstanceIndex, _owner->getUniverseMatrix());

	writeGpuInstance(system_);
}

void StaticGeometryModel::destroy(const ptr<render::RenderSceneSystem> system_) {

	const auto srp = system_->getSceneResourcePool();

	srp->staticInstancePool.release(_sceneInstanceIndex);

	if (_gpuInstance) {
		removeInstance(*system_->getGpuSceneTables(), *_gpuInstance);
		_gpuInstance.reset();
	}
}

void StaticGeometryModel::capture(nmpt<render::MeshCaptureInterface> mci_) const noexcept {

	const auto transform = _owner->getUniverseMatrix();

	/**/

	#if FALSE
	for (const auto& material : _overrideMaterials) {

		const auto guard = material->acquire(resource::ResourceUsageFlag::eRead);
		cmd_->bindMaterial(MaterialIdentifier {}, guard.imm());
	}

	const auto meshGuard = _staticGeometryResource->acquire(resource::ResourceUsageFlag::eRead);
	cmd_->bindStaticMesh(meshGuard.imm());

	cmd_->bindStaticMeshInstance(nullptr/*{ trans * rotation * scale }*/);
	cmd_->drawStaticMeshIdx(1uL, 0uL, meshGuard->indices()->size(), 0uL);
	#endif
}

const ptr<const engine::assets::StaticGeometry> StaticGeometryModel::geometryAsset() const noexcept {
	return _staticGeometryAsset;
}

cref<smr<engine::graphics::StaticGeometryResource>> StaticGeometryModel::geometryResource() const noexcept {
	return _staticGeometryResource;
}

void StaticGeometryModel::writeGpuInstance(const ptr<render::RenderSceneSystem> system_) {

	auto tables = system_->getGpuSceneTables();
	if (tables == nullptr) {
		return;
	}

	auto geometry = GeometryId {};
	if (_staticGeometryResource != nullptr) {
		// The guard reads the published mesh, so a reload in place shows up after its publish.
		const auto guard = _staticGeometryResource->acquire(resource::ResourceUsageFlag::eRead);
		if (const auto mesh = guard.imm(); mesh != nullptr) {
			geometry = mesh->geometry();
		}
	}

	if (geometry == GeometryId {}) {
		if (_gpuInstance) {
			removeInstance(*tables, *_gpuInstance);
			_gpuInstance.reset();
		}

		_gpuGeometry = geometry;
		return;
	}

	if (not _gpuInstance && geometry != _gpuGeometry) {
		_gpuInstance = tables->allocateDynamic();
	}
	_gpuGeometry = geometry;

	// Equal writes cost no upload, so every update writes.
	if (_gpuInstance) {
		writeInstance(*tables, *_gpuInstance, { .world = _owner->getUniverseMatrix(), .geometry = geometry });
	}
}
