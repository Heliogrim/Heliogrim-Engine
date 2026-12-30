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

	srp->lightSourcePool.write(_sceneLightIndex, makeStoreLight());

}

void SpotLightModel::update(const ptr<render::RenderSceneSystem> system_) {

	const auto srp = system_->getSceneResourcePool();
	srp->lightSourcePool.write(_sceneLightIndex, makeStoreLight());
}

void SpotLightModel::destroy(const ptr<render::RenderSceneSystem> system_) {

	const auto srp = system_->getSceneResourcePool();
	srp->lightSourcePool.release(_sceneLightIndex);
}

void SpotLightModel::capture(nmpt<render::LightCaptureInterface> lci_) const noexcept {}

hg::engine::graphics::GlslLight SpotLightModel::makeStoreLight() const {

	const auto origin = Cast<SpotLightComponent>(owner());
	return makeSpotLight(
		origin->getLuminance(),
		_owner->getUniverseLocation().into(),
		_owner->getUniverseRotator().rotated(math::vec3_down),
		origin->getDistanceLimit(),
		origin->getInnerCone(),
		origin->getOuterCone()
	);
}
