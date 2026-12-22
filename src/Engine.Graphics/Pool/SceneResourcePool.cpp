#include "SceneResourcePool.hpp"

#include "../Texture/TextureFactory.hpp"

using namespace hg::engine::graphics;
using namespace hg;

SceneResourcePool::SceneResourcePool(cref<sptr<Device>> device_) :
	_device(device_),
	staticInstancePool(device_),
	lightSourcePool(_device) {}

SceneResourcePool::~SceneResourcePool() = default;

void SceneResourcePool::setup() {

	const auto textureFactory = TextureFactory::get();

	staticInstancePool.setup(128uL);

	lightSourcePool.setup(32uL);
}

void SceneResourcePool::destroy() {
	lightSourcePool.destroy();

	staticInstancePool.destroy();
}

sptr<Device> SceneResourcePool::device() const noexcept {
	return _device;
}
