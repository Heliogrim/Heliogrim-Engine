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
	/** Everything that makes two descriptions interchangeable, the name excluded. */
	[[nodiscard]] u64 descriptionHash(ref<const ResourceDesc> desc_) noexcept;

	struct PersistentResource {
		/* a fresh allocation gets a fresh serial, as Vulkan may hand a destroyed handle out again */
		u64 serial;
		DeviceResource resource;
		HeapBlockRef block;
		/* a history slot reads defined contents only once a frame wrote it */
		/* set by the executor after a successful submit of a frame that wrote it */
		bool written = false;
		/* the offset passed to vkBind*Memory, exposed for tests */
		u64 boundOffset = 0uLL;
	};

	/**
	 * Persistent resources keyed by `(name, scope key, description hash)` (design 16.5). A changed description under the same
	 * name and scope replaces the old resource at once; the caller has retired every frame that still reads it.
	 */
	class PersistentStore {
	public:
		using this_type = PersistentStore;

		static constexpr u64 deviceScope = 0uLL;

		/** The scope of a target's target-relative persistent resources; never `deviceScope`. */
		[[nodiscard]] static constexpr u64 targetScope(const u64 targetKey_) noexcept {
			return targetKey_ | 1uLL << 63uLL;
		}

	public:
		PersistentStore(sptr<graphics::Device> device_, ref<ResourcePool> pool_, SceneCounts counts_);

		~PersistentStore();

	private:
		sptr<graphics::Device> _device;
		ref<ResourcePool> _pool;
		DeviceSizeQuery _sizes;
		u64 _serial = 1uLL;
		/* allocations not yet dropped */
		u64 _live = 0uLL;
		/* guards the entries: the renderer acquires while frames submit and mark writes from other fibers */
		mutable concurrent::SpinMutex _lock;
		std::map<std::tuple<String, u64, u64>, uptr<PersistentResource>> _entries;
		/* replaced device-scoped resources, kept alive for the caller to `discard` */
		Vector<uptr<PersistentResource>> _replaced;

		void drop(ref<PersistentResource> entry_);

		[[nodiscard]] ptr<PersistentResource> slot(StringView name_, u64 scope_, ref<const ResourceDesc> desc_, ref<const TargetExtent> target_);

	public:
		/** Whether the resource follows the target's extent, and so must not be device-scoped. */
		[[nodiscard]] static bool isTargetRelative(ref<const ResourceDesc> desc_) noexcept;

		/** The device-scoped resources replaced since the last call; frames of any target may still read them. */
		[[nodiscard]] Vector<uptr<PersistentResource>> takeReplaced();

		/** Frees resources from `takeReplaced` once no frame reads them. */
		void discard(Vector<uptr<PersistentResource>> resources_);

		/** The frames reading a replaced resource must be retired. `scope_` is `deviceScope` (extent-independent resources only, else this throws) or a `targetScope`; `nullptr` when the pool cannot back it or the description needs no bytes. */
		[[nodiscard]] ptr<const PersistentResource> acquire(
			StringView name_,
			u64 scope_,
			ref<const ResourceDesc> desc_,
			ref<const TargetExtent> target_
		);

		/** Replaces and destroys only this target's entries; the target's frames must be retired. */
		void releaseTarget(u64 targetKey_);

		/** Resources allocated so far, replaced ones included; for tests and counters. */
		[[nodiscard]] u64 allocations() const noexcept {
			concurrent::SpinLock guard { _lock };
			return _serial - 1uLL;
		}

		/** Resources allocated and not yet freed, deferred ones included; for tests and counters. */
		[[nodiscard]] u64 live() const noexcept {
			concurrent::SpinLock guard { _lock };
			return _live;
		}

		/** Called by the executor after a successful submit of a frame that wrote `resource_`. */
		void markWritten(ptr<const PersistentResource> resource_);

		struct History {
			ptr<const PersistentResource> write;
			/* frame N-1's write; its contents are undefined on the first frame */
			ptr<const PersistentResource> read;
			/* false until the ring rotated once after a write; the contents are undefined before */
			bool readValid;
		};

		/** A ring of two per `RenderTarget`, flipped every frame; the frame slot of a replaced slot must be idle. */
		[[nodiscard]] History history(
			StringView name_,
			u64 targetKey_,
			ref<const ResourceDesc> desc_,
			ref<const TargetExtent> target_,
			u64 frame_
		);
	};
}
