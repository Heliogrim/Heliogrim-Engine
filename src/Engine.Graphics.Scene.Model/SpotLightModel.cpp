#include "SpotLightModel.hpp"

#include <cstring>

import Engine.ACS;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Components;
import Engine.Reflect;
import Engine.Render.Scene;

using namespace hg::engine::graphics::scene;
using namespace hg;

SpotLightModel::SpotLightModel(const ptr<SceneComponent> owner_) :
	InheritMeta(owner_),
	_sceneLightIndex() {}

SpotLightModel::~SpotLightModel() = default;

void SpotLightModel::create(const ptr<render::RenderSceneSystem> system_) {

	const auto srp = system_->getSceneResourcePool();

	auto result = srp->lightSourcePool.acquire();
	_sceneLightIndex = result.instanceIndex;

	/**/

	const GlslLight storeLight {
		// Cast<SpotLightComponent>(owner())->getLuminance(),
		// _owner->getUniverseTransform().location().into(),
		// _owner->getUniverseTransform().rotator().euler(),
		// Cast<SpotLightComponent>(owner())->getDistanceLimit()
	};

	// TODO: Spot-Light Cone

	/**/

	srp->lightSourcePool.write(_sceneLightIndex, storeLight);

}

void SpotLightModel::update(const ptr<render::RenderSceneSystem> system_) {}

void SpotLightModel::destroy(const ptr<render::RenderSceneSystem> system_) {

	const auto srp = system_->getSceneResourcePool();
	srp->lightSourcePool.release(_sceneLightIndex);
}

void SpotLightModel::capture(nmpt<render::LightCaptureInterface> lci_) const noexcept {}
