#pragma once

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import std;
#endif

namespace hg::engine::render::graph {
	struct DeviceBlock {
		/* names the block to its source; unique per source */
		u64 token = 0uLL;

		vk::DeviceMemory memory {};

		u64 size = 0uLL;

		/* where the block starts inside `memory`; the allocator sub-allocates small sizes */
		u64 offset = 0uLL;
	};

	/** The pool's only view of device memory, so a test can fail an allocation on demand. */
	struct BlockSource {
		virtual ~BlockSource() = default;

		[[nodiscard]] virtual Opt<DeviceBlock> allocate(const u64 size_, const u64 alignment_, const u32 memoryTypeBits_) = 0;

		virtual void free(DeviceBlock block_) = 0;
	};

	/** Device-local blocks from the engine allocator. */
	class DeviceBlockSource final :
		public BlockSource {
	public:
		explicit DeviceBlockSource(sptr<graphics::Device> device_);

		~DeviceBlockSource() override;

	private:
		sptr<graphics::Device> _device;
		u64 _next = 1uLL;
		DenseMap<u64, uptr<graphics::memory::AllocatedMemory>> _live;
		std::atomic<u64> _allocations { 0uLL };

	public:
		/** Successful allocations so far, freed blocks included. */
		[[nodiscard]] u64 allocations() const noexcept {
			return _allocations.load();
		}

		[[nodiscard]] Opt<DeviceBlock> allocate(const u64 size_, const u64 alignment_, const u32 memoryTypeBits_) override;

		void free(DeviceBlock block_) override;
	};

	struct HeapBlockRef {
		u64 id = 0uLL;
		DeviceBlock block {};
	};

	/**
	 * Per device. Free blocks are matched on `(size class, memory type bits)`; the size class is the next power of two of the
	 * size, so a block serves any later request of its class. Blocks of switched-off branches are evicted first (design 9.2).
	 */
	class ResourcePool {
	public:
		using this_type = ResourcePool;

	public:
		ResourcePool(ref<BlockSource> source_, GraphPolicy policy_ = {});

		~ResourcePool();

	private:
		struct Entry {
			u64 id = 0uLL;
			DeviceBlock block {};
			u64 sizeClass = 0uLL;
			u64 alignment = 0uLL;
			u32 memoryTypeBits = 0uL;
			bool inUse = false;
			bool switchedOff = false;
			u64 lastUsed = 0uLL;
		};

	private:
		ref<BlockSource> _source;
		GraphPolicy _policy;
		u64 _frame = 0uLL;
		u64 _nextId = 1uLL;
		// shortcut: linear scan over the entries, upgrade to a map by key when a device holds hundreds of blocks.
		Vector<Entry> _entries;
		/* the render tick drives a renderer's targets one after another; this catches a second caller in debug */
		std::atomic_flag _busy {};

		/* blocks handed back from any thread (a retire queue drain, a target release); folded in on the frame path */
		concurrent::SpinMutex _returnLock;
		Vector<std::pair<u64, bool>> _returned;
		/* swapped with `_returned` on the frame path, so both keep their capacity and a release rarely allocates */
		Vector<std::pair<u64, bool>> _folding;

	public:
		/** `None` when the device refuses the block even after eviction. */
		[[nodiscard]] Opt<HeapBlockRef> acquireBlock(const u64 size_, const u64 alignment_, const u32 memoryTypeBits_);

		/**
		 * Hands the block back from any thread; it counts as in use until the next `acquireBlock`, `tick` or `evict` takes it
		 * in. `switchedOff` marks that its branch did not run, so eviction takes it first.
		 */
		void release(ref<const HeapBlockRef> block_, const bool switchedOff_ = false);

		/** Releases blocks unused for `transientReleaseDelayFrames` frames. */
		void tick(const u64 frame_);

		/** Frees unused blocks, switched-off ones first, then the least recently used, until `bytes_` are free. */
		u64 evict(const u64 bytes_);

		[[nodiscard]] std::size_t blockCount() const noexcept;

	private:
		/* frame path only */
		void takeReturned();

		void drop(std::size_t index_);
	};
}
