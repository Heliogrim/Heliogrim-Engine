#include "AliasPlan.hpp"

import std;

using namespace hg::engine::render::graph;
using namespace hg;

AliasPlan hg::engine::render::graph::planAliases(
	ref<const ExpandedGraph> graph_,
	ref<const Lifetimes> lifetimes_,
	ref<SizeQuery> sizes_,
	ref<const TargetExtent> target_
) {
	const auto& decl = graph_.declaration;

	// The live passes touching each resource, for the branch checks.
	auto users = Vector<Vector<u32>>(decl.resources.size());
	for (u32 idx = 0u; idx < decl.passes.size(); ++idx) {
		if (not graph_.live[idx]) {
			continue;
		}

		for (const auto* accesses : { &decl.passes[idx].reads, &decl.passes[idx].writes }) {
			for (const auto& access : *accesses) {
				users[access.version.handle.index].push_back(idx);
			}
		}
	}

	const auto overlap = [&](const ResourceHandle left_, const ResourceHandle right_) {
		auto allExclusive = true;
		for (const auto left : users[left_.index]) {
			for (const auto right : users[right_.index]) {
				const auto split = splitAt(decl, decl.passes[left].scope, decl.passes[right].scope);
				if (split.has_value() && decl.branchings[*split].diverge) {
					return true;
				}

				allExclusive = allExclusive && exclusive(decl, left, right);
			}
		}

		const auto& l = lifetimes_.at(left_);
		const auto& r = lifetimes_.at(right_);
		return l.first <= r.last && r.first <= l.last && not allExclusive;
	};

	struct Item {
		ResourceHandle handle;
		MemoryRequirement need;
	};

	auto items = Vector<Item> {};
	for (const auto& [handle, interval] : lifetimes_) {
		items.push_back(Item { handle, sizes_.of(decl.resources[handle.index].desc, target_) });
	}

	std::ranges::sort(
		items,
		[](const Item& left_, const Item& right_) {
			return left_.need.size != right_.need.size ? left_.need.size > right_.need.size : left_.handle.index < right_.handle.index;
		}
	);

	auto plan = AliasPlan {};
	auto residents = Vector<Vector<ResourceHandle>> {};
	for (const auto& item : items) {
		const auto alignUp = [&](const u64 offset_) {
			const auto align = std::max<u64>(1u, item.need.alignment);
			return (offset_ + align - 1u) / align * align;
		};

		Opt<HeapPlacement> found = None;
		for (u32 block = 0u; block < plan.blocks.size() && not found.has_value(); ++block) {
			if ((plan.blocks[block].memoryTypeBits & item.need.memoryTypeBits) == 0u) {
				continue;
			}

			auto taken = Vector<HeapPlacement> {};
			for (const auto resident : residents[block]) {
				if (overlap(item.handle, resident)) {
					taken.push_back(plan.placement.at(resident));
				}
			}

			// The lowest free offset is the block start or right after a taken range.
			// shortcut: no bufferImageGranularity gap between a buffer and an image in one block, add it when buffers and images share alias blocks on a device with granularity > 1
			auto candidates = Vector<u64> { 0u };
			for (const auto& range : taken) {
				candidates.push_back(alignUp(range.offset + range.size));
			}

			std::ranges::sort(candidates);
			for (const auto offset : candidates) {
				const auto free = std::ranges::none_of(
					taken,
					[&](const HeapPlacement& range_) {
						return offset < range_.offset + range_.size && range_.offset < offset + item.need.size;
					}
				);
				if (free && offset + item.need.size <= plan.blocks[block].size) {
					found = SomeVal<HeapPlacement>(block, offset, item.need.size);
					break;
				}
			}
		}

		if (not found.has_value()) {
			plan.blocks.push_back(HeapBlock { item.need.size, item.need.alignment, item.need.memoryTypeBits });
			residents.emplace_back();
			found = SomeVal<HeapPlacement>(static_cast<u32>(plan.blocks.size() - 1uz), 0u, item.need.size);
		}

		plan.blocks[found->block].memoryTypeBits &= item.need.memoryTypeBits;
		plan.blocks[found->block].alignment = std::max(plan.blocks[found->block].alignment, item.need.alignment);
		residents[found->block].push_back(item.handle);
		plan.placement.emplace(item.handle, *found);
	}

	return plan;
}
