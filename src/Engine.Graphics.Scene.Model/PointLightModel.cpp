#include "PointLightModel.hpp"

#include <cstring>

import Engine.ACS;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Components;
import Engine.Reflect;
import Engine.Render.Scene;

using namespace hg::engine::graphics::scene;
using namespace hg;

PointLightModel::PointLightModel(const ptr<SceneComponent> owner_) :
	InheritMeta(owner_),
	_sceneLightIndex() {}

PointLightModel::~PointLightModel() {}

void PointLightModel::create(const ptr<render::RenderSceneSystem> system_) {

	auto origin = Cast<PointLightComponent>(owner());

	/**/

	const auto srp = system_->getSceneResourcePool();

	const auto result = srp->lightSourcePool.acquire();
	_sceneLightIndex = result.instanceIndex;

	/**/

	const auto storeLight = makePointLight(origin->getLuminance(), _owner->getUniverseLocation().into(), origin->getDistanceLimit());

	/**/

	srp->lightSourcePool.write(_sceneLightIndex, storeLight);

}

void PointLightModel::update(const ptr<render::RenderSceneSystem> system_) {

	auto origin = Cast<PointLightComponent>(owner());

	const auto srp = system_->getSceneResourcePool();

	/**/

	const auto storeLight = makePointLight(origin->getLuminance(), _owner->getUniverseLocation().into(), origin->getDistanceLimit());

	/**/

	srp->lightSourcePool.write(_sceneLightIndex, storeLight);
}

void PointLightModel::destroy(const ptr<render::RenderSceneSystem> system_) {

	const auto srp = system_->getSceneResourcePool();
	srp->lightSourcePool.release(_sceneLightIndex);
}

void PointLightModel::capture(nmpt<render::LightCaptureInterface> lci_) const noexcept {}
