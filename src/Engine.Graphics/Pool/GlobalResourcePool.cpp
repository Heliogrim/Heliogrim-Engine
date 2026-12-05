#include "GlobalResourcePool.hpp"

#include "Engine.Graphics/Geometry/Vertex.hpp"
#include "../Buffer/SparseBufferView.hpp"
#include "../Texture/SparseTextureView.hpp"
#include "../Texture/TextureFactory.hpp"

import Engine.Asserts;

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
	{
		concurrent::SpinLock guard { registryLock };
		std::erase(registry, this);
	}
	// Views do not own their atlas: each must be destroyed before the pool frees the atlases here.
	// shortcut: no assert on liveViews() == 0, the default textures (#352) leak their views past teardown; assert once #352 is fixed
}

void GlobalResourcePool::setup() {

	constexpr auto preAllocatedVertexSize = 1024uLL * 1024uLL * 1024uLL * sizeof(vertex);
	constexpr auto preAllocatedIndexSize = 1024uLL * 1024uLL * 1024uLL * sizeof(u32);

	/**/

	assert(_vertexBuffers.empty());
	_globalVertexBuffer._vkBufferUsage = vk::BufferUsageFlagBits::eVertexBuffer
		| vk::BufferUsageFlagBits::eTransferSrc
		| vk::BufferUsageFlagBits::eTransferDst;
	_globalVertexBuffer.setup(preAllocatedVertexSize);

	/**/

	assert(_indexBuffers.empty());

	_globalIndexBuffer._vkBufferUsage = vk::BufferUsageFlagBits::eIndexBuffer
		| vk::BufferUsageFlagBits::eTransferSrc
		| vk::BufferUsageFlagBits::eTransferDst;
	_globalIndexBuffer.setup(preAllocatedIndexSize);

	/**/

	{
		concurrent::SpinLock guard { registryLock };
		registry.push_back(this);
	}
}

void GlobalResourcePool::destroy() {

	{
		concurrent::SpinLock guard { registryLock };
		std::erase(registry, this);
	}

	/**
	 * Release unique pointers to virtual buffers for vertices
	 */
	for (auto& entry : _vertexBuffers) {
		entry.reset();
	}

	/**
	 * Release unique pointers to virtual buffers for indices
	 */
	for (auto& entry : _indexBuffers) {
		entry.reset();
	}

	/**
	 * Clear lists
	 */
	_indexBuffers.clear();
	_vertexBuffers.clear();

	/**/

	_globalVertexBuffer.destroy();
	_globalIndexBuffer.destroy();
}

cref<sptr<engine::graphics::Device>> GlobalResourcePool::device() const noexcept {
	return _device;
}

uptr<engine::graphics::SparseBufferView> GlobalResourcePool::allocateIndexBuffer(
	mref<IndexBufferAllocation> allocation_
) {

	assert(allocation_.size > 0uLL);
	auto result = _globalIndexBuffer.acquire(allocation_.size);
	if (result != nullptr) {
		return result;
	}

	::hg::breakpoint();

	/**/

	/**
	 * Create sparse vulkan buffer
	 */
	vk::BufferCreateInfo ci {
		vk::BufferCreateFlagBits::eSparseBinding | vk::BufferCreateFlagBits::eSparseResidency,
		allocation_.size,
		vk::BufferUsageFlagBits::eIndexBuffer | vk::BufferUsageFlagBits::eTransferDst,
		vk::SharingMode::eExclusive,
		0uL,
		nullptr,
		nullptr
	};

	auto buffer { _device->vkDevice().createBuffer(ci) };

	/**
	 * Store page meta data and allocate
	 */

	// Warning: The following memory management only works as long as the requested data size is less or equal to the memory requirements alignment
	const auto req { _device->vkDevice().getBufferMemoryRequirements(buffer) };
	const memory::MemoryLayout layout {
		req.alignment,
		MemoryProperty::eDeviceLocal,
		req.memoryTypeBits
	};

	/**
	 * Get suitable virtual memory instance
	 */
	auto memory {
		make_uptr<VirtualMemory>(
			_device->allocator(),
			layout,
			req.size
		)
	};

	/**
	 * Gather virtual buffer instance
	 */
	auto vb {
		make_uptr<SparseBuffer>(
			std::move(memory),
			allocation_.size,
			buffer,
			ci.usage
		)
	};

	/*
	u64 offset { 0uLL };
	s64 leftPageSize { static_cast<s64>(req.alignment) };
	for (const auto pageSize : pageSizes_) {

	    if ((leftPageSize -= pageSize) > 0) {
	        continue;
	    }

	    // TBD:
		::hg::breakpoint();
	}
	 */

	const auto required {
		(allocation_.size / req.alignment) +
		((allocation_.size % req.alignment) ? 1uLL : 0uLL)
	};

	for (u64 page { 0uLL }; page < required; ++page) {
		auto vp { vb->addPage(req.alignment, req.alignment * page) };

		#ifdef _DEBUG
		assert(vp->load());
		#else
		vp->load();
		#endif
	}

	/**
	 * Bind buffer and allocated memory
	 */
	vb->updateBindingData();
	vb->enqueueBindingSync(_device->graphicsQueue());

	/**
	 * Store and return virtual buffer
	 */
	auto* ptr { vb.get() };
	_indexBuffers.push_back(std::move(vb));

	//return ptr->makeView(/*offset*/0uLL, /*size*/ptr->memory()->size());
	return ptr->makeView(/*offset*/0uLL, /*size*/allocation_.size);
}

uptr<engine::graphics::SparseBufferView> GlobalResourcePool::allocateVertexBuffer(
	mref<VertexBufferAllocation> allocation_
) {

	assert(allocation_.size > 0uLL);
	auto result = _globalVertexBuffer.acquire(allocation_.size);
	if (result != nullptr) {
		return result;
	}

	::hg::breakpoint();

	/**/

	/**
	 * Create sparse vulkan buffer
	 */
	vk::BufferCreateInfo ci {
		vk::BufferCreateFlagBits::eSparseBinding | vk::BufferCreateFlagBits::eSparseResidency,
		allocation_.size,
		vk::BufferUsageFlagBits::eVertexBuffer | vk::BufferUsageFlagBits::eTransferDst,
		vk::SharingMode::eExclusive,
		0uL,
		nullptr,
		nullptr
	};

	auto buffer { _device->vkDevice().createBuffer(ci) };

	/**
	 * Store page meta data and allocate
	 */

	// Warning: The following memory management only works as long as the requested data size is less or equal to the memory requirements alignment
	const auto req { _device->vkDevice().getBufferMemoryRequirements(buffer) };
	const memory::MemoryLayout layout {
		req.alignment,
		MemoryProperty::eDeviceLocal,
		req.memoryTypeBits
	};

	/**
	 * Get suitable virtual memory instance
	 */
	auto memory {
		make_uptr<VirtualMemory>(
			_device->allocator(),
			layout,
			req.size
		)
	};

	/**
	 * Gather virtual buffer instance
	 */
	auto vb {
		make_uptr<SparseBuffer>(
			std::move(memory),
			allocation_.size,
			buffer,
			ci.usage
		)
	};

	/*
	u64 offset { 0uLL };
	s64 leftPageSize { static_cast<s64>(req.alignment) };
	for (const auto pageSize : pageSizes_) {

	    if ((leftPageSize -= pageSize) > 0) {
	        continue;
	    }

	    // TBD:
		::hg::breakpoint();
	}
	 */

	const auto required {
		(allocation_.size / req.alignment) +
		((allocation_.size % req.alignment) ? 1uLL : 0uLL)
	};

	for (u64 page { 0uLL }; page < required; ++page) {
		auto vp { vb->addPage(req.alignment, req.alignment * page) };

		#ifdef _DEBUG
		assert(vp->load());
		#else
		vp->load();
		#endif
	}

	/**
	 * Bind buffer and allocated memory
	 */
	vb->updateBindingData();
	vb->enqueueBindingSync(_device->graphicsQueue());

	/**
	 * Store and return virtual buffer
	 */
	auto* ptr { vb.get() };
	_vertexBuffers.push_back(std::move(vb));

	//return ptr->makeView(/*offset*/0uLL, /*size*/ptr->memory()->size());
	return ptr->makeView(/*offset*/0uLL, /*size*/allocation_.size);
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

	{
		concurrent::SpinLock atlasGuard { _atlasLock };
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
	{
		concurrent::SpinLock guard { _atlasLock };
		const auto it = std::ranges::find_if(_textureAtlas, [&](const auto& entry_) { return entry_.get() == atlas_.get(); });
		// Narrower views of the same atlas may outlive the freed one (texture streaming).
		if (it != _textureAtlas.end() && (*it)->liveViews() == 0uL) {
			released = std::move(*it);
			_textureAtlas.erase(it);
		}
	}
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
