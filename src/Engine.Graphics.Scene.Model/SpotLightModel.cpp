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

	auto origin = Cast<SpotLightComponent>(owner());

	/**/

	const auto srp = system_->getSceneResourcePool();

	auto result = srp->lightSourcePool.acquire();
	_sceneLightIndex = result.instanceIndex;

	/**/

	// TODO: Fill in luminance, location, direction and distance limit; an empty light is written to the pool.
	const GlslLight storeLight {
	};

	// TODO: Spot-Light Cone
	origin->_innerCone;
	origin->_outerCone;

	/**/

	srp->lightSourcePool.write(_sceneLightIndex, storeLight);

}

void SpotLightModel::update(const ptr<render::RenderSceneSystem> system_) {}

void SpotLightModel::destroy(const ptr<render::RenderSceneSystem> system_) {

	const auto srp = system_->getSceneResourcePool();
	srp->lightSourcePool.release(_sceneLightIndex);
}

void SpotLightModel::capture(nmpt<render::LightCaptureInterface> lci_) const noexcept {}
