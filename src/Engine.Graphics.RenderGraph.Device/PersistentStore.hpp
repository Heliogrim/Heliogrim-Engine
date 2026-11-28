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

		/* set once a frame recorded the UNDEFINED to resting transition; a fresh allocation is in UNDEFINED */
		bool initialised = false;

		/* ordinal of the last frame that wrote it; the history ring reads the larger one */
		u64 writtenAt = 0uLL;

		/* the offset passed to vkBind*Memory, exposed for tests */
		u64 boundOffset = 0uLL;

		/* the frame that last acquired it; only tracked for identity-scoped entries */
		u64 lastUsed = 0uLL;

		/* views of `resource.image`, created lazily; a replaced allocation brings its own */
		uptr<ViewCache> views {};
	};

	/**
	 * Persistent resources keyed by `(name, scope key, description hash)` (design 16.5). A changed description under the same
	 * name and scope replaces the old resource at once; the caller has retired every frame that still reads it.
	 */
	class PersistentStore {
	public:
		using this_type = PersistentStore;

		constexpr static u64 deviceScope = 0uLL;

		/** The scope of a target's target-relative persistent resources; never `deviceScope`. */
		[[nodiscard]] constexpr static u64 targetScope(const u64 targetKey_) noexcept {
			return targetKey_ | 1uLL << 63uLL;
		}

		/** The scope of persistent resources bound to a content serial (never a pointer): bit 62 set and bit 63 clear, so it never meets `deviceScope` or a `targetScope`. Throws for 0 and for a serial that has bit 62 or 63 set, so two serials never share a scope. */
		[[nodiscard]] constexpr static u64 identityScope(const u64 identity_) {
			if (identity_ == 0uLL || (identity_ >> 62uLL) != 0uLL) {
				throw std::logic_error("An identity scope needs a non-zero content serial below 2^62.");
			}
			return identity_ | 1uLL << 62uLL;
		}

		[[nodiscard]] constexpr static bool isIdentityScope(const u64 scope_) noexcept {
			return (scope_ >> 62uLL) == 1uLL;
		}

	public:
		struct History {
			ptr<const PersistentResource> write;

			/* frame N-1's write; its contents are undefined on the first frame */
			ptr<const PersistentResource> read;

			/* false until the ring rotated once after a write; the contents are undefined before */
			bool readValid;
		};

	public:
		PersistentStore(sptr<graphics::Device> device_, ref<ResourcePool> pool_, SceneCounts counts_);

		~PersistentStore();

	private:
		struct KeyHash {
			[[nodiscard]] std::size_t operator()(const std::tuple<String, u64, u64>& key_) const noexcept {
				auto seed = std::hash<String> {}(std::get<0>(key_));
				hash::hash_combine(seed, static_cast<std::size_t>(std::get<1>(key_)));
				hash::hash_combine(seed, static_cast<std::size_t>(std::get<2>(key_)));
				return seed;
			}
		};

	private:
		sptr<graphics::Device> _device;
		ref<ResourcePool> _pool;
		DeviceSizeQuery _sizes;
		u64 _serial = 1uLL;
		/* allocations not yet dropped */
		u64 _live = 0uLL;

		/* guards the entries: the renderer acquires while frames submit and mark writes from other fibers */
		mutable concurrent::SpinMutex _lock;
		DenseMap<std::tuple<String, u64, u64>, uptr<PersistentResource>, KeyHash> _entries;
		u64 _writeTick = 0uLL;

		/* replaced device-scoped resources, kept alive for the caller to `discard` */
		Vector<uptr<PersistentResource>> _replaced;

	public:
		/** Whether the resource follows the target's extent, and so must not be device-scoped. */
		[[nodiscard]] static bool isTargetRelative(ref<const ResourceDesc> desc_) noexcept;

		/** The device-scoped resources replaced since the last call; frames of any target may still read them. */
		[[nodiscard]] Vector<uptr<PersistentResource>> takeReplaced();

		/** Frees resources from `takeReplaced` once no frame reads them. */
		void discard(mref<Vector<uptr<PersistentResource>>> resources_);

		/** The frames reading a replaced resource must be retired. `scope_` is `deviceScope` or an `identityScope` (extent-independent resources only, else this throws) or a `targetScope`; `frame_` stamps identity-scoped entries for `evictIdentities`; `nullptr` when the pool cannot back it or the description needs no bytes. */
		[[nodiscard]] ptr<const PersistentResource> acquire(
			const StringView name_,
			const u64 scope_,
			ref<const ResourceDesc> desc_,
			ref<const TargetExtent> target_,
			const u64 frame_ = 0uLL
		);

		/** Moves identity-scoped entries not acquired for `delay_` frames to the replaced list; call `takeReplaced` after. */
		void evictIdentities(const u64 frame_, const u32 delay_);

		/** Replaces and destroys only this target's entries; the target's frames must be retired. */
		void releaseTarget(const u64 targetKey_);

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

		/** Resources a frame wrote since their allocation; for tests and counters. */
		[[nodiscard]] u64 writtenCount() const noexcept {
			concurrent::SpinLock guard { _lock };
			return static_cast<u64>(std::ranges::count_if(_entries, [](const auto& item_) { return item_.second->written; }));
		}

		/** Called by the executor after a successful submit of a frame that wrote `resource_`. */
		void markWritten(ptr<const PersistentResource> resource_);

		/** Whether a frame wrote `resource_` since its allocation; false for a replaced or released one. */
		[[nodiscard]] bool isWritten(ptr<const PersistentResource> resource_);

		/** False until the executor submitted the UNDEFINED to resting transition of a fresh allocation. */
		[[nodiscard]] bool initialised(ptr<const PersistentResource> resource_);

		/** Called by the executor after that transition was submitted. */
		void markInitialised(ptr<const PersistentResource> resource_);

		/** A ring of two per `RenderTarget`, flipped every frame; the frame slot of a replaced slot must be idle. */
		[[nodiscard]] History history(
			const StringView name_,
			const u64 targetKey_,
			ref<const ResourceDesc> desc_,
			ref<const TargetExtent> target_,
			const u64 frame_
		);

	private:
		void drop(ref<PersistentResource> entry_);

		[[nodiscard]] ptr<PersistentResource> slot(
			const StringView name_,
			const u64 scope_,
			ref<const ResourceDesc> desc_,
			ref<const TargetExtent> target_
		);
	};
}
