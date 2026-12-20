#include "Barriers.hpp"

#include "Switches.hpp"

import Engine.Graphics;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	using State = SubresourceState;

	struct Target {
		vk::ImageLayout layout;
		vk::PipelineStageFlags2 stage;
		vk::AccessFlags2 access;
		bool write;
		/** Frame end: barrier every subresource whose state differs from its resting state. */
		bool settle;
	};

	using Tracked = ResourceState;

	/** What one pass does to one subresource, merged over every access that touches it. */
	struct Use {
		AccessFlags access;
		vk::ImageLayout layout;
		vk::ImageAspectFlags aspect;

		[[nodiscard]] bool operator==(ref<const Use> other_) const noexcept {
			return access.unwrap == other_.access.unwrap && layout == other_.layout && aspect == other_.aspect;
		}
	};

	/** Subresource uses of one resource in one pass, mip-major like `Tracked::states`. */
	struct Uses {
		ResourceHandle handle;
		Vector<Opt<Use>> slots;
	};

	[[nodiscard]] Target targetOf(const PassKind kind_, const AccessFlags access_, const bool image_) noexcept;

	[[nodiscard]] State initialOf(ref<const DeclaredResource> resource_, const bool image_) noexcept;

	[[nodiscard]] Opt<State> transition(ref<State> state_, ref<const Target> target_) noexcept;

	[[nodiscard]] Range resolve(const Range range_, const u32 total_) noexcept;

	[[nodiscard]] vk::ImageAspectFlags aspectOf(const vk::Format format_) noexcept;

	[[nodiscard]] ResourceView narrow(ResourceView view_, ref<const Tracked> tracked_) noexcept;

	void emit(ref<BarrierSet> set_, ref<const Tracked> tracked_, ResourceView view_, ref<const State> from_, ref<const Target> to_);

	void apply(ref<BarrierSet> set_, ref<Tracked> tracked_, ref<const ResourceView> view_, ref<const Target> target_);
}

bool hg::engine::render::graph::isWriteAccess(const AccessFlags access_) noexcept {
	static const auto writeAccesses = AccessFlags { Access::eStorageWrite } | Access::eAtomic | Access::eColorWrite | Access::eDepthWrite
		| Access::eTransferDst | Access::eAccelBuild;
	return static_cast<bool>(access_ & writeAccesses);
}

vk::ImageLayout hg::engine::render::graph::layoutOf(const AccessFlags access_) noexcept {
	// Storage writes need GENERAL whatever else the pass does with the image.
	if (access_ & (AccessFlags { Access::eStorageWrite } | Access::eAtomic)) {
		return vk::ImageLayout::eGeneral;
	}

	if (access_ & Access::eColorWrite) {
		return vk::ImageLayout::eColorAttachmentOptimal;
	}

	if (access_ & Access::eDepthWrite) {
		return vk::ImageLayout::eDepthStencilAttachmentOptimal;
	}

	if (access_ & Access::eDepthRead) {
		return vk::ImageLayout::eDepthStencilReadOnlyOptimal;
	}

	if (access_ & Access::eSampled) {
		return vk::ImageLayout::eShaderReadOnlyOptimal;
	}

	if (access_ & Access::eTransferSrc) {
		return vk::ImageLayout::eTransferSrcOptimal;
	}

	if (access_ & Access::eTransferDst) {
		return vk::ImageLayout::eTransferDstOptimal;
	}

	if (access_ & Access::ePresent) {
		return vk::ImageLayout::ePresentSrcKHR;
	}

	// Storage reads.
	return vk::ImageLayout::eGeneral;
}

vk::PipelineStageFlags2 hg::engine::render::graph::stageOf(const PassKind kind_, const AccessFlags access_) noexcept {
	using Stage = vk::PipelineStageFlagBits2;

	const auto shader = [&]() -> vk::PipelineStageFlags2 {
		if (kind_ == PassKind::eGraphics) {
			// The pass kind does not say which graphics stage reads, so both shader stages wait.
			return Stage::eVertexShader | Stage::eFragmentShader;
		}

		if (kind_ == PassKind::eCompute) {
			return Stage::eComputeShader;
		}

		if (kind_ == PassKind::eRayTracing) {
			return Stage::eRayTracingShaderKHR;
		}

		return Stage::eAllCommands;
	}();

	vk::PipelineStageFlags2 stage {};
	if (access_ & (AccessFlags { Access::eSampled } | Access::eStorageRead | Access::eStorageWrite | Access::eAtomic |
		Access::eAccelRead)) {
		stage |= shader;
	}

	if (access_ & Access::eColorWrite) {
		stage |= Stage::eColorAttachmentOutput;
	}

	if (access_ & (AccessFlags { Access::eDepthRead } | Access::eDepthWrite)) {
		stage |= Stage::eEarlyFragmentTests | Stage::eLateFragmentTests;
	}

	if (access_ & (AccessFlags { Access::eTransferSrc } | Access::eTransferDst)) {
		stage |= Stage::eAllTransfer;
	}

	if (access_ & Access::eIndirectRead) {
		stage |= Stage::eDrawIndirect;
	}

	if (access_ & (AccessFlags { Access::eAccelBuild } | Access::eAccelBuildInput)) {
		stage |= Stage::eAccelerationStructureBuildKHR;
	}

	if (access_ & Access::ePresent) {
		stage |= Stage::eBottomOfPipe;
	}

	if (access_ & Access::eHostRead) {
		stage |= Stage::eHost;
	}

	return stage;
}

vk::AccessFlags2 hg::engine::render::graph::accessOf(const AccessFlags access_) noexcept {
	using Bit = vk::AccessFlagBits2;

	vk::AccessFlags2 access {};
	if (access_ & Access::eSampled) {
		access |= Bit::eShaderSampledRead;
	}

	if (access_ & Access::eStorageRead) {
		access |= Bit::eShaderStorageRead;
	}

	if (access_ & (AccessFlags { Access::eStorageWrite } | Access::eAtomic)) {
		access |= Bit::eShaderStorageRead | Bit::eShaderStorageWrite;
	}

	if (access_ & Access::eColorWrite) {
		access |= Bit::eColorAttachmentRead | Bit::eColorAttachmentWrite;
	}

	if (access_ & Access::eDepthRead) {
		access |= Bit::eDepthStencilAttachmentRead;
	}

	if (access_ & Access::eDepthWrite) {
		access |= Bit::eDepthStencilAttachmentRead | Bit::eDepthStencilAttachmentWrite;
	}

	if (access_ & Access::eTransferSrc) {
		access |= Bit::eTransferRead;
	}

	if (access_ & Access::eTransferDst) {
		access |= Bit::eTransferWrite;
	}

	if (access_ & Access::eIndirectRead) {
		access |= Bit::eIndirectCommandRead;
	}

	if (access_ & Access::eAccelBuildInput) {
		// Buffer inputs; deriveBarriers swaps this for AS read when the input is an acceleration structure.
		access |= Bit::eShaderRead;
	}

	if (access_ & Access::eAccelBuild) {
		access |= Bit::eAccelerationStructureWriteKHR;
	}

	if (access_ & Access::eAccelRead) {
		access |= Bit::eAccelerationStructureReadKHR;
	}

	if (access_ & Access::eHostRead) {
		access |= Bit::eHostRead;
	}

	return access;
}

ResourceStates hg::engine::render::graph::initialStates(ref<const ExpandedGraph> graph_) {
	const auto& decl = graph_.declaration;
	auto tracked = ResourceStates {};
	tracked.reserve(decl.resources.size());
	for (const auto& resource : decl.resources) {
		if (std::holds_alternative<SetDesc>(resource.desc)) {
			tracked.push_back(None);
			continue;
		}

		const auto* const image = std::get_if<ImageDesc>(&resource.desc);
		const auto mips = image ? std::max(image->mips, 1u) : 1u;
		const auto layers = image ? std::max(image->layers, 1u) : 1u;
		tracked.push_back(
			Tracked {
				.image = image != nullptr,
				.mips = mips,
				.layers = layers,
				.aspect = image ? aspectOf(image->format) : vk::ImageAspectFlags {},
				.states = Vector<State>(mips * layers, initialOf(resource, image != nullptr))
			}
		);
	}

	// A frame-start history read tracks as its own pseudo resource at `index + N`, as it binds the previous frame's slot.
	for (u32 idx = 0u; idx < decl.resources.size(); ++idx) {
		tracked.push_back(decl.resources[idx].lifetime == Lifetime::eHistory ? tracked[idx] : ResourceStates::value_type { None });
	}

	return tracked;
}

RangeBarriers hg::engine::render::graph::deriveRange(
	ResourceStates start_,
	const std::span<const PassHandle> passes_,
	ref<const ExpandedGraph> graph_
) {
	const auto& decl = graph_.declaration;
	auto& tracked = start_;
	auto result = RangeBarriers { .beforePass = Vector<BarrierSet>(passes_.size()), .end = {} };
	for (u32 position = 0u; position < passes_.size(); ++position) {
		const auto& pass = decl.passes[passes_[position].index];

		// Uses within one pass merge per subresource, a read and a write needing different layouts meet in GENERAL (depth test plus depth write keep the attachment layout); each contiguous
		// run of equal use becomes one transition, so no subresource is transitioned twice in one barrier set and untouched ones not at all.
		auto uses = Vector<Uses> {};
		for (const auto* accesses : { &pass.reads, &pass.writes }) {
			for (const auto& original : *accesses) {
				auto access = original;
				if (accesses == &pass.reads && access.version.n == 0uL && decl.resources[access.view.handle.index].lifetime ==
					Lifetime::eHistory) {
					access.view.handle.index += static_cast<u32>(decl.resources.size());
				}

				const auto& entry = tracked[access.view.handle.index];
				if (not entry.has_value()) {
					continue;
				}

				auto found = std::ranges::find(uses, access.view.handle, &Uses::handle);
				// shortcut: no debug cross-check that a GENERAL read+write matches the rendering layout or that history pseudo handles stay below 2N, add asserts when the tracker grows
				if (found == uses.end()) {
					found = uses.insert(uses.end(), Uses { access.view.handle, Vector<Opt<Use>>(entry->states.size()) });
				}

				const auto view = narrow(access.view, *entry);
				const auto layout = layoutOf(access.access);
				for (u32 mip = view.mips.first; mip < view.mips.first + view.mips.count; ++mip) {
					for (u32 layer = view.layers.first; layer < view.layers.first + view.layers.count; ++layer) {
						auto& slot = found->slots[mip * entry->layers + layer];
						if (not slot.has_value()) {
							slot = Use { access.access, layout, view.aspect };
							continue;
						}

						// depth test and depth write of one attachment share its attachment layout, which the rendering scope binds
						const auto merged = slot->access | access.access;
						const auto attachmentOnly = (merged.unwrap & ~(AccessFlags { Access::eDepthRead } | Access::eDepthWrite).unwrap) == 0;
						slot = Use {
							merged, slot->layout == layout ? layout : attachmentOnly ? layoutOf(merged) : vk::ImageLayout::eGeneral,
							slot->aspect | view.aspect
						};
					}
				}
			}
		}

		for (const auto& [handle, slots] : uses) {
			auto& entry = *tracked[handle.index];
			// Runs of equal use along the layers of one mip; consecutive mips with identical runs share their transitions.
			const auto runsOf = [&](const u32 mip_) {
				auto runs = Vector<std::pair<Range, Use>> {};
				for (u32 layer = 0u; layer < entry.layers; ++layer) {
					const auto& slot = slots[mip_ * entry.layers + layer];
					if (not slot.has_value()) {
						continue;
					}

					if (not runs.empty() && runs.back().second == *slot && runs.back().first.first + runs.back().first.count == layer) {
						++runs.back().first.count;
						continue;
					}

					runs.emplace_back(Range { layer, 1u }, *slot);
				}

				return runs;
			};
			for (u32 mip = 0u; mip < entry.mips;) {
				const auto runs = runsOf(mip);
				u32 next = mip + 1u;
				while (next < entry.mips && runsOf(next) == runs) {
					++next;
				}

				for (const auto& [layers, use] : runs) {
					auto view = whole(handle);
					view.mips = Range { mip, next - mip };
					view.layers = layers;
					// Without separateDepthStencilLayouts a layout change must name both aspects of a depth/stencil image.
					constexpr auto depthStencil = vk::ImageAspectFlagBits::eDepth | vk::ImageAspectFlagBits::eStencil;
					view.aspect = (entry.aspect & depthStencil) == depthStencil ? entry.aspect : use.aspect;
					auto target = targetOf(pass.kind, use.access, entry.image);
					const auto& desc = decl.resources[handle.index % decl.resources.size()].desc;
					const auto* const set = std::get_if<SetDesc>(&desc);
					if ((use.access & Access::eAccelBuildInput)
						&& (std::holds_alternative<AccelDesc>(desc) || (set != nullptr && set->elements ==
							ResourceKind::eAccelerationStructure))) {
						target.access = (target.access & ~vk::AccessFlags2 { vk::AccessFlagBits2::eShaderRead })
							| vk::AccessFlagBits2::eAccelerationStructureReadKHR;
					}

					target.layout = entry.image ? use.layout : vk::ImageLayout::eUndefined;
					apply(result.beforePass[position], entry, view, target);
				}

				mip = next;
			}
		}
	}

	result.end = std::move(start_);
	return result;
}

BarrierSet hg::engine::render::graph::settle(
	ref<ResourceStates> states_,
	ref<const ResourceView> view_,
	const vk::ImageLayout layout_,
	const vk::PipelineStageFlags2 stage_,
	const vk::AccessFlags2 access_
) {
	auto result = BarrierSet {};
	auto& entry = states_[view_.handle.index];
	if (entry.has_value()) {
		const Target target {
			.layout = entry->image ? layout_ : vk::ImageLayout::eUndefined, .stage = stage_, .access = access_, .write = false,
			.settle = true
		};
		apply(result, *entry, narrow(view_, *entry), target);
	}

	return result;
}

FrameBarriers hg::engine::render::graph::deriveBarriers(ref<const Vector<PassHandle>> ordered_, ref<const ExpandedGraph> graph_) {
	const auto& decl = graph_.declaration;
	auto range = deriveSwitched(ordered_, graph_);
	auto& tracked = range.end;
	auto result = FrameBarriers { .beforePass = std::move(range.beforePass), .frameEnd = {} };

	for (u32 idx = 0u; idx < tracked.size(); ++idx) {
		const auto& resource = decl.resources[idx % decl.resources.size()];
		auto& entry = tracked[idx];
		if (resource.lifetime == Lifetime::eTransient || not entry.has_value()) {
			continue;
		}

		const auto initial = initialOf(resource, entry->image);
		const Target resting {
			.layout = initial.layout, .stage = initial.readStage, .access = initial.readAccess, .write = false, .settle = true
		};
		apply(result.frameEnd, *entry, narrow(whole(ResourceHandle { idx }), *entry), resting);
	}

	return result;
}

/**/

namespace {
	[[nodiscard]] Target targetOf(const PassKind kind_, const AccessFlags access_, const bool image_) noexcept {
		return Target {
			.layout = image_ ? layoutOf(access_) : vk::ImageLayout::eUndefined,
			.stage = stageOf(kind_, access_),
			.access = accessOf(access_),
			.write = isWriteAccess(access_),
			.settle = false
		};
	}

	[[nodiscard]] State initialOf(ref<const DeclaredResource> resource_, const bool image_) noexcept {
		if (resource_.lifetime == Lifetime::eTransient) {
			// Aliased memory may hold a previous occupant, whose writes the first use must wait on (design Task 7.1).
			// shortcut: waits on all prior work, as the alias plan is extent bound and placed after compile; narrow to the previous occupant's last stage once compile sees the plan
			return State {
				.layout = vk::ImageLayout::eUndefined,
				.writeStage = vk::PipelineStageFlagBits2::eAllCommands,
				.writeAccess = vk::AccessFlagBits2::eMemoryWrite,
				.readStage = {},
				.readAccess = {}
			};
		}

		// Validate rejects a non-transient without one.
		const auto resting = resource_.resting.value();
		const auto stage = stageOf(PassKind::eGraphics, resting.access);
		const auto access = accessOf(resting.access);
		return State {
			.layout = image_ ? resting.layout : vk::ImageLayout::eUndefined,
			.writeStage = stage,
			.writeAccess = access,
			.readStage = stage,
			.readAccess = access
		};
	}

	/** Returns the barrier source when one is needed and advances the state to the target. */
	[[nodiscard]] Opt<State> transition(ref<State> state_, ref<const Target> target_) noexcept {
		const auto before = state_;
		const auto covered = (target_.stage & ~state_.readStage) == vk::PipelineStageFlags2 {}
			&& (target_.access & ~state_.readAccess) == vk::AccessFlags2 {};
		const auto needed = target_.settle
			// Reads outside the target stage must be chained in, as the next writer waits only on the canonical stage.
			?
			state_.layout != target_.layout || (not covered && state_.writeStage != vk::PipelineStageFlags2 {})
			|| (state_.readStage & ~target_.stage) != vk::PipelineStageFlags2 {} :
			target_.write || state_.layout != target_.layout || (not covered && state_.writeStage != vk::PipelineStageFlags2 {});

		if (target_.settle) {
			// A settled subresource is in exactly the join state, so settling it again is a no-op.
			state_ = State {
				.layout = target_.layout, .writeStage = target_.stage, .writeAccess = target_.access, .readStage = target_.stage,
				.readAccess = target_.access
			};
		} else if (target_.write) {
			state_ = State {
				.layout = target_.layout,
				.writeStage = target_.stage,
				.writeAccess = target_.access,
				.readStage = {},
				.readAccess = {}
			};
		} else if (state_.layout != target_.layout) {
			state_.layout = target_.layout;
			state_.readStage = target_.stage;
			state_.readAccess = target_.access;
		} else {
			state_.readStage |= target_.stage;
			state_.readAccess |= target_.access;
		}

		return needed ? SomeVal<State>(before) : None;
	}

	[[nodiscard]] Range resolve(const Range range_, const u32 total_) noexcept {
		const auto first = std::min(range_.first, total_);
		const auto count = range_.count == Range::remaining ? total_ - first : std::min(range_.count, total_ - first);
		return Range { first, count };
	}

	[[nodiscard]] vk::ImageAspectFlags aspectOf(const vk::Format format_) noexcept {
		vk::ImageAspectFlags aspect {};
		if (vk::hasDepthComponent(format_)) {
			aspect |= vk::ImageAspectFlagBits::eDepth;
		}

		if (vk::hasStencilComponent(format_)) {
			aspect |= vk::ImageAspectFlagBits::eStencil;
		}

		return aspect ? aspect : vk::ImageAspectFlags { vk::ImageAspectFlagBits::eColor };
	}

	/** Resolves the ranges and drops the aspects the format lacks. */
	[[nodiscard]] ResourceView narrow(ResourceView view_, ref<const Tracked> tracked_) noexcept {
		view_.mips = resolve(view_.mips, tracked_.mips);
		view_.layers = resolve(view_.layers, tracked_.layers);
		if (tracked_.image) {
			view_.aspect &= tracked_.aspect;
		}

		return view_;
	}

	void emit(ref<BarrierSet> set_, ref<const Tracked> tracked_, ResourceView view_, ref<const State> from_, ref<const Target> to_) {
		const auto srcStage = from_.writeStage | from_.readStage;
		if (tracked_.image) {
			set_.images.push_back(
				ImageBarrier {
					.view = view_,
					.srcStage = srcStage,
					.dstStage = to_.stage,
					.srcAccess = from_.writeAccess,
					.dstAccess = to_.access,
					.oldLayout = from_.layout,
					.newLayout = to_.layout
				}
			);
			return;
		}

		set_.buffers.push_back(
			BufferBarrier {
				.view = view_, .srcStage = srcStage, .dstStage = to_.stage, .srcAccess = from_.writeAccess, .dstAccess = to_.access
			}
		);
	}

	/** One barrier for the whole view when every subresource shares its source, one per subresource otherwise. */
	void apply(ref<BarrierSet> set_, ref<Tracked> tracked_, ref<const ResourceView> view_, ref<const Target> target_) {
		if (not tracked_.image) {
			if (const auto from = transition(tracked_.states.front(), target_); from.has_value()) {
				emit(set_, tracked_, view_, *from, target_);
			}

			return;
		}

		const auto mips = resolve(view_.mips, tracked_.mips);
		const auto layers = resolve(view_.layers, tracked_.layers);
		auto sources = Vector<std::pair<ResourceView, State>> {};
		for (u32 mip = mips.first; mip < mips.first + mips.count; ++mip) {
			for (u32 layer = layers.first; layer < layers.first + layers.count; ++layer) {
				if (const auto from = transition(tracked_.states[mip * tracked_.layers + layer], target_); from.has_value()) {
					auto single = view_;
					single.mips = Range { mip, 1u };
					single.layers = Range { layer, 1u };
					sources.emplace_back(single, *from);
				}
			}
		}

		if (sources.empty()) {
			return;
		}

		const auto uniform = sources.size() == static_cast<u64>(mips.count) * layers.count
			&& std::ranges::all_of(sources, [&](const auto& source_) { return source_.second == sources.front().second; });
		if (uniform) {
			auto merged = view_;
			merged.mips = mips;
			merged.layers = layers;
			emit(set_, tracked_, merged, sources.front().second, target_);
			return;
		}

		for (const auto& [view, from] : sources) {
			emit(set_, tracked_, view, from, target_);
		}
	}
}
