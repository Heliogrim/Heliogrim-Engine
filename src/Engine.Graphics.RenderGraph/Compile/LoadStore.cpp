#include "LoadStore.hpp"

import Engine.Graphics;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

LoadStore hg::engine::render::graph::deriveLoadStore(
	ref<const Vector<PassHandle>> ordered_,
	ref<const ExpandedGraph> graph_,
	const u32 position_,
	ref<const ResourceView> view_
) {
	const auto& decl = graph_.declaration;
	const auto& resource = decl.resources[view_.handle.index];
	const auto touches = [&](const auto& access_) { return overlaps(access_.view, view_); };
	// A read-only attachment use writes nothing back.
	const auto writes = std::ranges::any_of(decl.passes[ordered_[position_].index].writes, touches);
	// The first writer in each switch branch decides its own load, so sibling branches do not count.
	const auto usedAt = [&](const u32 at_) {
		if (exclusive(decl, ordered_[at_].index, ordered_[position_].index)) {
			return false;
		}

		const auto& pass = decl.passes[ordered_[at_].index];
		return std::ranges::any_of(pass.reads, touches) || std::ranges::any_of(pass.writes, touches);
	};
	const auto positions = std::views::iota(0u, static_cast<u32>(ordered_.size()));
	const auto earlier = std::ranges::any_of(positions | std::views::take(position_), usedAt);
	// A later writer loads, so any later use keeps the content.
	const auto later = std::ranges::any_of(positions | std::views::drop(position_ + 1u), usedAt);

	const auto* const image = std::get_if<ImageDesc>(&resource.desc);
	if (resource.lifetime != Lifetime::eTransient) {
		const auto keep = writes ? vk::AttachmentStoreOp::eStore : vk::AttachmentStoreOp::eNone;
		// Design 16.3: the frame's first writer clears; eKeepLast asks for last frame's content instead.
		if (not earlier && writes && resource.unwritten != Unwritten::eKeepLast && image != nullptr && image->clear.has_value()) {
			return LoadStore { .load = vk::AttachmentLoadOp::eClear, .store = keep, .clear = image->clear };
		}

		return LoadStore { .load = vk::AttachmentLoadOp::eLoad, .store = keep, .clear = None };
	}

	const auto store = not writes ? vk::AttachmentStoreOp::eNone : later ? vk::AttachmentStoreOp::eStore : vk::AttachmentStoreOp::eDontCare;
	if (earlier) {
		return LoadStore { .load = vk::AttachmentLoadOp::eLoad, .store = store, .clear = None };
	}

	if (image != nullptr && image->clear.has_value()) {
		return LoadStore { .load = vk::AttachmentLoadOp::eClear, .store = store, .clear = image->clear };
	}

	return LoadStore { .load = vk::AttachmentLoadOp::eDontCare, .store = store, .clear = None };
}

Vector<Vector<AttachmentOps>> hg::engine::render::graph::deriveAttachmentOps(
	ref<const Vector<PassHandle>> ordered_,
	ref<const ExpandedGraph> graph_
) {
	const auto isAttachment = [](const auto& access_) {
		return static_cast<bool>(access_.access & (AccessFlags { Access::eColorWrite } | Access::eDepthWrite | Access::eDepthRead));
	};

	auto result = Vector<Vector<AttachmentOps>> {};
	result.reserve(ordered_.size());

	for (u32 position = 0u; position < ordered_.size(); ++position) {
		const auto& pass = graph_.declaration.passes[ordered_[position].index];
		auto& ops = result.emplace_back();

		for (const auto* accesses : { &pass.writes, &pass.reads }) {
			for (const auto& access : *accesses | std::views::filter(isAttachment)) {
				ops.push_back(AttachmentOps { access.view, deriveLoadStore(ordered_, graph_, position, access.view) });
			}
		}
	}

	return result;
}
