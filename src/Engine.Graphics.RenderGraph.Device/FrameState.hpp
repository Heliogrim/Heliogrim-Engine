#pragma once

#include "DeviceSizeQuery.hpp"
#include "ResourcePool.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::graph {
	/**
	 * Per `RenderTarget` and frame slot. Plans the aliasing of the compiled graph for the target extent (D3) and backs each heap block
	 * with a pool block. An extent change or a grown scene count re-plans here; the compiled graph is never touched. Every transient
	 * starts each frame undefined (D5), so nothing here feeds the barriers.
	 */
	class FrameState {
	public:
		using this_type = FrameState;

	public:
		enum class Growth : u8 {
			/* still fits, or not an `eSceneCount` buffer */
			eFits,

			eGrown,

			/* the pool could not back the re-planned blocks */
			eFailed
		};

	public:
		FrameState(
			sptr<graphics::Device> device_,
			ref<ResourcePool> pool_,
			Arci<const CompiledGraph> compiled_,
			SceneCounts counts_,
			const TargetExtent target_
		);

		~FrameState();

	private:
		sptr<graphics::Device> _device;
		ref<ResourcePool> _pool;
		Arci<const CompiledGraph> _compiled;
		DeviceSizeQuery _sizes;
		TargetExtent _target;
		AliasPlan _plan;
		Vector<ResourceHandle> _off;
		Vector<Opt<HeapBlockRef>> _blocks;
		DenseMap<ResourceHandle, DeviceResource, ResourceHandleHash> _resources;
		/* destroyed before the image they view */
		DenseMap<u32, uptr<ViewCache>> _views;

	public:
		/**
		 * The frame slot must be idle. Backs every block with resources; blocks holding only resources of `switchedOff_` branches go back to the pool, marked, so memory
		 * pressure evicts them first. `false` when the pool could not back a block; the rest stays usable.
		 */
		bool activate(Vector<ResourceHandle> switchedOff_ = {});

		/** The frame slot must be idle: resources are recreated for `target_`. */
		bool remap(const TargetExtent target_);

		/** The frame slot must be idle. Re-plans when the scene count outgrew the `eSceneCount` buffer. */
		[[nodiscard]] Growth grow(const ResourceHandle handle_);

		/** Whether any `eSceneCount` buffer no longer fits its planned block at `counts_`; the renderer then re-plans aside. */
		[[nodiscard]] bool outgrown(ref<const SceneCounts> counts_) const;

		[[nodiscard]] TargetExtent target() const noexcept;

		[[nodiscard]] ref<const AliasPlan> plan() const noexcept;

		[[nodiscard]] ref<const Arci<const CompiledGraph>> compiled() const noexcept;

		[[nodiscard]] Opt<DeviceResource> resource(const ResourceHandle handle_) const;

	private:
		void release();
	};
}
