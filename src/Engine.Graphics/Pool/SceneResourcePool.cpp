#include "SceneResourcePool.hpp"

#include "../Texture/TextureFactory.hpp"

using namespace hg::engine::graphics;
using namespace hg;

SceneResourcePool::SceneResourcePool(cref<sptr<Device>> device_) :
	_device(device_),
	_system(nullptr),
	staticInstancePool(device_),
	staticAabbPool(_device),
	lightSourcePool(_device) {}

SceneResourcePool::~SceneResourcePool() = default;

void SceneResourcePool::setup() {

	const auto textureFactory = TextureFactory::get();

	staticInstancePool.setup(128uL);
	staticAabbPool.setup(128uL);

	lightSourcePool.setup(32uL);
}

void SceneResourcePool::destroy() {
	lightSourcePool.destroy();

	staticAabbPool.destroy();
	staticInstancePool.destroy();
}

sptr<Device> SceneResourcePool::device() const noexcept {
	return _device;
}

nmpt<engine::render::RenderSceneSystem> SceneResourcePool::system() const noexcept {
	return _system;
}
