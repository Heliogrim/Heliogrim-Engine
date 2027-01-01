#include "DirectionalLightModel.hpp"

#include <cstring>

import Engine.ACS;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Components;
import Engine.Reflect;
import Engine.Render.Scene;

using namespace hg::engine::graphics::scene;
using namespace hg;

DirectionalLightModel::DirectionalLightModel(const ptr<SceneComponent> owner_) :
	InheritMeta(owner_),
	_sceneLightIndex() {}

DirectionalLightModel::~DirectionalLightModel() = default;

math::fvec3 DirectionalLightModel::getLightDirection() const noexcept {
	auto origin = Cast<DirectionalLightComponent>(owner());
	return origin->getDirection().rotated(math::vec3_down).normalized();
}

math::fvec3 DirectionalLightModel::getLuminance() const noexcept {
	return Cast<DirectionalLightComponent>(owner())->getLuminance();
}

void DirectionalLightModel::create(const ptr<render::RenderSceneSystem> system_) {

	auto origin = Cast<DirectionalLightComponent>(owner());
	const auto srp = system_->getSceneResourcePool();

	/**/

	{
		auto result = srp->lightSourcePool.acquire();
		_sceneLightIndex = result.instanceIndex;

		/**/

		const auto storeLight = makeDirectionalLight(origin->getLuminance(), origin->getDirection().rotated(math::vec3_down));

		/**/

		srp->lightSourcePool.write(_sceneLightIndex, storeLight);
	}

}

void DirectionalLightModel::update(const ptr<render::RenderSceneSystem> system_) {

	auto origin = Cast<DirectionalLightComponent>(owner());

	const auto srp = system_->getSceneResourcePool();

	/**/

	const auto storeLight = makeDirectionalLight(origin->getLuminance(), origin->getDirection().rotated(math::vec3_down));

	/**/

	srp->lightSourcePool.write(_sceneLightIndex, storeLight);
}

void DirectionalLightModel::destroy(const ptr<render::RenderSceneSystem> system_) {

	const auto srp = system_->getSceneResourcePool();
	srp->lightSourcePool.release(_sceneLightIndex);
}

void DirectionalLightModel::capture(nmpt<render::LightCaptureInterface> lci_) const noexcept {}
