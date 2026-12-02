#pragma once

#include "../Handle/Handle.hpp"
#include "ShardBuffers.hpp"
#include "SparseSet.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
#endif

namespace hg::engine::acs {
	struct SetOp {
		Handle handle;
		u32 order;
		bool insert;
	};

	/**
	 * Membership of one domain whose changes are collected per shard and applied at a barrier.
	 * Merge sorts by (location, uid, order), keeps the last op per key, then applies erases before inserts.
	 * The caller hands in distinct order values per handle; the set never breaks a tie.
	 */
	class DeferredSparseSet {
	public:
		DeferredSparseSet(const DomainId domain_, const u16 shards_);

	private:
		SparseSet _set;
		ShardBuffers<SetOp> _buffers;

	public:
		[[nodiscard]] ShardWriter<SetOp> claim(const u16 shard_) noexcept;

	public:
		/**
		 * Barrier: no writer may be live.
		 * @returns the number of applied changes
		 */
		u32 merge();

	public:
		/**
		 * Membership as of the last merge.
		 */
		[[nodiscard]] ref<const SparseSet> set() const noexcept;
	};
}
