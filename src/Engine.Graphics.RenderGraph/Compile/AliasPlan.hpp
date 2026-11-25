#pragma once

#include "Lifetimes.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::render::graph {
	struct MemoryRequirement {
		u64 size;
		u64 alignment;
		u32 memoryTypeBits;
	};

	/**
	 * Injected, so the device layer can answer with `vkGetDeviceImageMemoryRequirements`; it folds
	 * `bufferImageGranularity` into `alignment`, since images and buffers may share a block.
	 */
	struct SizeQuery {
		virtual ~SizeQuery() = default;

		[[nodiscard]] virtual MemoryRequirement of(ref<const ResourceDesc> desc_, ref<const TargetExtent> target_) = 0;
	};

	struct HeapBlock {
		u64 size;
		/* the block base must satisfy the largest alignment of any resident, as offsets are block-relative */
		u64 alignment;
		/* the memory types every placed resource accepts */
		u32 memoryTypeBits;
	};

	/** `Placement` already names a pass's slot placement. */
	struct HeapPlacement {
		u32 block;
		u64 offset;
		u64 size;
	};

	struct AliasPlan {
		Vector<HeapBlock> blocks;
		DenseMap<ResourceHandle, HeapPlacement, ResourceHandleHash> placement;
	};

	/**
	 * Greedy by size, descending (ties by handle index): each transient goes to the lowest aligned offset of the
	 * first block with a shared memory type where no resource with an overlapping lifetime occupies those bytes,
	 * else into a new block of its own size. Different branches of one switch never overlap; of a diverge, always.
	 */
	[[nodiscard]] AliasPlan planAliases(
		ref<const ExpandedGraph> graph_,
		ref<const Lifetimes> lifetimes_,
		ref<SizeQuery> sizes_,
		ref<const TargetExtent> target_
	);
}
