#pragma once

#include <Engine.Common/Sal.hpp>

#include "__fwd.hpp"
#include "../Device/Device.hpp"
#include "../Geometry/GeometryTables.hpp"
#include "../Texture/SparseTexture.hpp"

/**/

#include "SparseRangePooled.hpp"
#include "../Texture/TextureFactory.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::graphics::pool {
	struct IndexBufferAllocation {
		u64 size;
	};

	struct VertexBufferAllocation {
		u64 size;
	};

	typedef SparseTextureBuildPayload SparseTextureAllocation;

	/**/

	class GlobalResourcePool final {
	public:
		using this_type = GlobalResourcePool;

	public:
		GlobalResourcePool(cref<sptr<Device>> device_);

		GlobalResourcePool(mref<this_type>) noexcept = delete;

		GlobalResourcePool(cref<this_type>) = delete;

		~GlobalResourcePool();

	public:
		void setup();

		void destroy();

	protected:
		sptr<Device> _device;

	public:
		[[nodiscard]] cref<sptr<Device>> device() const noexcept;

		/** Current sizes of the global vertex and index pools, in elements. */
		[[nodiscard]] PoolLimits poolLimits() const;

	private:
		/**
		 * Vertex Buffer
		 */
		SparseRangePooled<void> _globalVertexBuffer;

	private:
		/**
		 * Index Buffer
		 */
		SparseRangePooled<void> _globalIndexBuffer;

	private:
		uptr<GeometryTables> _geometryTables;

	public:
		/** Valid from `setup()` to `destroy()`. */
		[[nodiscard]] ref<GeometryTables> geometryTables() noexcept;

	private:
		/**
		 * Texture Atlas
		 */
		u32 _atlasMaxLayers;
		math::uivec2 _atlasMaxLayerExtent;
		math::uivec2 _atlasMinLayerExtent;

		math::uivec2 _atlasMaxSpatialExtent;
		math::uivec2 _atlasMinSpatialExtent;

		Vector<uptr<SparseTexture>> _textureAtlas;
		mutable concurrent::SpinMutex _atlasLock {};

		/**
		 * Test/tool hook: OR'ed into the atlas usage. Production leaves it empty
		 * (redundant usage flags can cost barrier flushes / disable optimisations).
		 */
		vk::ImageUsageFlags _extraImageUsage {};

	public:
		void setExtraImageUsage(const vk::ImageUsageFlags usage_) noexcept {
			_extraImageUsage = usage_;
		}

	public:
		[[nodiscard]] _Success_(return != nullptr) uptr<SparseBufferView> allocateIndexBuffer(
			_In_ mref<IndexBufferAllocation> allocation_
		);

		[[nodiscard]] _Success_(return != nullptr) uptr<SparseBufferView> allocateVertexBuffer(
			_In_ mref<VertexBufferAllocation> allocation_
		);

		[[nodiscard]] _Success_(return != nullptr) uptr<SparseTextureView> allocateSparseTexture(
			_In_ mref<SparseTextureAllocation> allocation_
		);

	public:
		void releaseVertexBuffer(mref<uptr<SparseBufferView>> view_);

		void releaseIndexBuffer(mref<uptr<SparseBufferView>> view_);

		/** @returns the atlas when it was released (no live views); the caller destroys it, outside any pool lock. */
		[[nodiscard]] uptr<SparseTexture> releaseSparseTexture(nmpt<const SparseTexture> atlas_);

		[[nodiscard]] u64 liveSparseTextures() const;

		/** Test hook: returned vertex and index ranges not yet reused. */
		[[nodiscard]] u64 releasedRanges() const {
			return _globalVertexBuffer.releasedRanges() + _globalIndexBuffer.releasedRanges();
		}

	public:
		/**
		 * Free functions have no capture and tests own private pools: find the owning pool from the freed object.
		 * Released into nothing (leaked range, view just deleted) when no live pool owns it.
		 */
		static void releaseOwnedBuffer(mref<uptr<SparseBufferView>> view_);

		/** An invalid id is ignored. */
		static void releaseOwnedGeometry(ref<const SparseBufferView> vertices_, const GeometryId id_);

		static void releaseOwnedTexture(nmpt<const SparseTexture> atlas_);
	};
}
