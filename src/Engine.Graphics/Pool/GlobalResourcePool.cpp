#include "GlobalResourcePool.hpp"

#include "../Buffer/SparseBufferView.hpp"
#include "../Geometry/Vertex.hpp"
#include "../Texture/SparseTextureView.hpp"
#include "../Texture/TextureFactory.hpp"

import Engine.Asserts;
import Engine.Logging;

using namespace hg::engine::graphics::pool;
using namespace hg;

namespace {
	hg::concurrent::SpinMutex registryLock {};
	Vector<ptr<hg::engine::graphics::pool::GlobalResourcePool>> registry {};
}

GlobalResourcePool::GlobalResourcePool(cref<sptr<Device>> device_) :
	_device(device_),
	_globalVertexBuffer(device_),
	_globalIndexBuffer(device_),
	_atlasMaxLayers(128uL),
	_atlasMaxLayerExtent({ 8192uL }),
	_atlasMinLayerExtent({ 16uL }),
	_atlasMaxSpatialExtent({ 0uL }),
	_atlasMinSpatialExtent({ 0uL }) {}

GlobalResourcePool::~GlobalResourcePool() {
	withLock(registryLock, [&] { std::erase(registry, this); });
	// Views do not own their atlas: each must be destroyed before the pool frees the atlases here.
	// shortcut: no assert on liveViews() == 0, the default textures (#352) leak their views past teardown; assert once #352 is fixed
}

void GlobalResourcePool::setup() {

	// Requested sizes; SparseRangePooled clamps them to what the device can bind (OC6).
	constexpr auto preAllocatedVertexSize = 1024uLL * 1024uLL * 1024uLL * sizeof(vertex);
	constexpr auto preAllocatedIndexSize = 1024uLL * 1024uLL * 1024uLL * sizeof(u32);

	/**/

	_globalVertexBuffer._vkBufferUsage = vk::BufferUsageFlagBits::eVertexBuffer
		| vk::BufferUsageFlagBits::eTransferSrc
		| vk::BufferUsageFlagBits::eTransferDst;
	_globalVertexBuffer.setup(preAllocatedVertexSize, sizeof(vertex));

	/**/

	_globalIndexBuffer._vkBufferUsage = vk::BufferUsageFlagBits::eIndexBuffer
		| vk::BufferUsageFlagBits::eTransferSrc
		| vk::BufferUsageFlagBits::eTransferDst;
	_globalIndexBuffer.setup(preAllocatedIndexSize, sizeof(u32));

	/**/

	_geometryTables = make_uptr<GeometryTables>(_device->graphicsQueue()->retire(), _device);

	/**/

	withLock(registryLock, [&] { registry.push_back(this); });
}

void GlobalResourcePool::destroy() {

	withLock(registryLock, [&] { std::erase(registry, this); });

	// Freed directly: the graphics queue is closed by now and a `defer` on it asserts.
	_geometryTables.reset();
	_globalVertexBuffer.destroy();
	_globalIndexBuffer.destroy();
}

cref<sptr<engine::graphics::Device>> GlobalResourcePool::device() const noexcept {
	return _device;
}

engine::graphics::PoolLimits GlobalResourcePool::poolLimits() const {
	return {
		.vertexCount = _globalVertexBuffer.usableSize() / sizeof(vertex),
		.indexCount = _globalIndexBuffer.usableSize() / sizeof(u32)
	};
}

ref<engine::graphics::GeometryTables> GlobalResourcePool::geometryTables() noexcept {
	return *_geometryTables;
}

uptr<engine::graphics::SparseBufferView> GlobalResourcePool::allocateIndexBuffer(
	mref<IndexBufferAllocation> allocation_
) {

	assert(allocation_.size > 0uLL);
	auto result = _globalIndexBuffer.acquire(allocation_.size);
	if (result != nullptr) {
		return result;
	}

	IM_CORE_ERRORF(
		"The global index buffer pool is exhausted or got no device memory: requested {} bytes, {} bytes left in its tail",
		allocation_.size,
		_globalIndexBuffer.tailSpace()
	);

	return nullptr;
}

uptr<engine::graphics::SparseBufferView> GlobalResourcePool::allocateVertexBuffer(
	mref<VertexBufferAllocation> allocation_
) {

	assert(allocation_.size > 0uLL);
	auto result = _globalVertexBuffer.acquire(allocation_.size);
	if (result != nullptr) {
		return result;
	}

	IM_CORE_ERRORF(
		"The global vertex buffer pool is exhausted or got no device memory: requested {} bytes, {} bytes left in its tail",
		allocation_.size,
		_globalVertexBuffer.tailSpace()
	);

	return nullptr;
}

uptr<engine::graphics::SparseTextureView> GlobalResourcePool::allocateSparseTexture(
	mref<SparseTextureAllocation> allocation_
) {
	u32 layers { 1uL };

	// Warning: Temporary Solution
	if (allocation_.type == TextureType::eCube && allocation_.extent.z == 1uL) {
		layers = 6uL;
	} else if (allocation_.extent.z != 1uL || allocation_.type != TextureType::e2d) {
		// Warning: Currently only support single layer 2d images
		::hg::breakpoint();
		return {};
	}

	assert(allocation_.extent.x <= _atlasMaxLayerExtent.x);
	assert(allocation_.extent.y <= _atlasMaxLayerExtent.y);

	/**
	 * Try find a suitable texture atlas
	 */
	ptr<SparseTexture> atlas { nullptr };
	uptr<SparseTextureView> view {};

	withLock(
		_atlasLock,
		[&] {
			for (const auto& candidate : _textureAtlas) {

				const auto hasMip { candidate->mipLevels() > 1uL };
				const auto isFormat { candidate->format() == allocation_.format };
				const auto isExtent {
					hasMip ?
					(allocation_.extent.x <= candidate->width() && allocation_.extent.y <= candidate->height()) :
					(allocation_.extent.x == candidate->width() && allocation_.extent.y == candidate->height())
				};

				if (isFormat && isExtent) {
					atlas = candidate.get();
				}
			}
		}
	);

	/**
	 *
	 */
	// TODO: reuse needs the view made under the same _atlasLock hold as the pick (a release in between would free the atlas)
	atlas = nullptr;
	if (atlas == nullptr) {

		/**/
		TextureType payloadType { allocation_.type == TextureType::eCube ? TextureType::eCube : TextureType::e2dArray };
		if (allocation_.format == TextureFormat::eR8G8B8A8Srgb) {
			payloadType = allocation_.type;
		}
		/**/

		atlas = TextureFactory::get()->buildVirtual(
			{
				layers/* TODO: Layers */,
				allocation_.extent,
				allocation_.format,
				allocation_.mipLevels,
				payloadType,
				vk::ImageAspectFlagBits::eColor,
				vk::ImageUsageFlagBits::eSampled | vk::ImageUsageFlagBits::eTransferDst | _extraImageUsage,
				vk::MemoryPropertyFlagBits::eDeviceLocal,
				vk::SharingMode::eExclusive
			}
		);

		auto uatlas { std::unique_ptr<SparseTexture>(atlas) };
		concurrent::SpinLock atlasGuard { _atlasLock };
		_textureAtlas.push_back(std::move(uatlas));
		// Pinned before the unlock: a release of a stale pointer to the same address must see a live view.
		view = atlas->makeView({ 0uL, layers - 1uL }, allocation_.mipLevels);
	}

	/**/

	// Attention: This is just a workaround to prevent unfitting view bindings. We need to checkout a better solution...
	if (allocation_.type == TextureType::e2d && atlas->type() == TextureType::e2dArray) {
		TextureFactory::get()->buildView(*view, { .type = TextureType::e2d });
	}

	return view;
}

void GlobalResourcePool::releaseVertexBuffer(mref<uptr<SparseBufferView>> view_) {
	_globalVertexBuffer.release(std::move(view_));
}

void GlobalResourcePool::releaseIndexBuffer(mref<uptr<SparseBufferView>> view_) {
	_globalIndexBuffer.release(std::move(view_));
}

uptr<engine::graphics::SparseTexture> GlobalResourcePool::releaseSparseTexture(nmpt<const SparseTexture> atlas_) {
	uptr<SparseTexture> released {};
	withLock(
		_atlasLock,
		[&] {
			const auto it = std::ranges::find_if(_textureAtlas, [&](const auto& entry_) { return entry_.get() == atlas_.get(); });
			// Narrower views of the same atlas may outlive the freed one (texture streaming).
			if (it != _textureAtlas.end() && (*it)->liveViews() == 0uL) {
				released = std::move(*it);
				_textureAtlas.erase(it);
			}
		}
	);
	// destroyed by the caller, outside the lock
	return released;
}

u64 GlobalResourcePool::liveSparseTextures() const {
	concurrent::SpinLock guard { _atlasLock };
	return _textureAtlas.size();
}

void GlobalResourcePool::releaseOwnedBuffer(mref<uptr<SparseBufferView>> view_) {
	if (view_ == nullptr) {
		return;
	}

	concurrent::SpinLock guard { registryLock };
	for (auto* const pool : registry) {
		if (pool->_globalVertexBuffer.owns(*view_)) {
			return pool->releaseVertexBuffer(std::move(view_));
		}
		if (pool->_globalIndexBuffer.owns(*view_)) {
			return pool->releaseIndexBuffer(std::move(view_));
		}
	}
}

void GlobalResourcePool::releaseOwnedGeometry(ref<const SparseBufferView> vertices_, const GeometryId id_) {
	if (id_ == GeometryId {}) {
		return;
	}

	const auto tables = withLock(
		registryLock,
		[&]() -> ptr<GeometryTables> {
			for (auto* const pool : registry) {
				if (pool->_globalVertexBuffer.owns(vertices_)) {
					return pool->_geometryTables.get();
				}
			}
			return nullptr;
		}
	);

	// Removed outside the registry lock: `remove` defers on the retire queue.
	if (tables != nullptr) {
		tables->remove(id_);
	}
}

void GlobalResourcePool::releaseOwnedTexture(nmpt<const SparseTexture> atlas_) {
	uptr<SparseTexture> released {};
	{
		concurrent::SpinLock guard { registryLock };
		for (auto* const pool : registry) {
			if (auto owned = pool->releaseSparseTexture(atlas_); owned != nullptr) {
				released = std::move(owned);
				break;
			}
		}
	}
	// the image and memory are freed outside the registry lock
}
