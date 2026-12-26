#include "Skybox.hpp"

#include <Engine.Common/__macro.hpp>

#include "../Command/CommandBuffer.hpp"
#include "../Geometry/Cube.hpp"
#include "../Texture/TextureFactory.hpp"

import Engine.Asserts;

using namespace hg::engine::graphics;
using namespace hg;

Skybox::Skybox(cref<sptr<Device>> device_) :
	_device(device_) {

	Cube cube {};
	cube.scale() = math::fvec2 { 1.F };
	cube.segments() = math::uivec2 { 1uL };

	_geometry = cube.convert();

	_cubemap = TextureFactory::get()->build(
		{
			{ 1024u, 1024u, 1u },
			TextureFormat::eR8G8B8A8Unorm,
			1,
			TextureType::eCube,
			vk::ImageAspectFlagBits::eColor,
			vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst,
			vk::MemoryPropertyFlagBits::eDeviceLocal,
			vk::SharingMode::eExclusive
		}
	);

	TextureFactory::get()->buildView(_cubemap);

	auto pool = _device->graphicsQueue()->pool();
	pool->lck().lock();
	CommandBuffer cmd = pool->make();
	cmd.begin();

	/**
	 * Transform Layout
	 */
	vk::ImageMemoryBarrier imb {
		vk::AccessFlags(),
		vk::AccessFlags(),
		vk::ImageLayout::eUndefined,
		vk::ImageLayout::eShaderReadOnlyOptimal,
		VK_QUEUE_FAMILY_IGNORED,
		VK_QUEUE_FAMILY_IGNORED,
		_cubemap.buffer().image(),
		{
			vk::ImageAspectFlagBits::eColor,
			0,
			_cubemap.mipLevels(),
			0,
			_cubemap.layer()
		}
	};

	cmd.vkCommandBuffer().pipelineBarrier(
		vk::PipelineStageFlagBits::eAllCommands,
		vk::PipelineStageFlagBits::eAllCommands,
		vk::DependencyFlags(),
		0,
		nullptr,
		0,
		nullptr,
		1,
		&imb
	);

	/**
	 *
	 */
	_cubemap.buffer()._vkLayout = vk::ImageLayout::eShaderReadOnlyOptimal;

	cmd.end();
	cmd.submitWait();
	cmd.release();

	pool->lck().unlock();

	::hg::todo_panic();
}

cref<Texture> Skybox::cubemap() const {
	return _cubemap;
}

ref<Texture> Skybox::cubemap() {
	return _cubemap;
}

ptr<const Mesh> Skybox::geometry() const {
	return _geometry;
}

ptr<const Mesh> Skybox::geometry() {
	return _geometry;
}
