#include "InstanceCull.hpp"

#include <Engine.Graphics.Render.Passes/ShaderStage.hpp>

import Engine.Asserts;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Render.Command;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import Engine.Graphics.Scene.Gpu;
import std;

using namespace hg::engine::render::graph;
using namespace hg::engine::graphics;
using namespace hg::engine::graphics::scene;
using namespace hg;

namespace {
	// The cell size 256 mirrors `cell::defaultLeafSize`; 1.9073486328125e-6 is the `margin` of the host culling.
	constexpr auto cullNodesSource = R"ASL(
@input (mode = bind, id = "sceneInstanceBlocks", class = storage, access = read) block nodes { u32[] values; };
@input (mode = bind, id = "cullEscapedNodes", class = storage, access = read) block escapes { u32[] values; };
@input (mode = bind, id = "cullViews", class = storage, access = read) block views { u32[] values; };
@input (mode = bind, id = "cullRoots", class = storage, access = read) block roots { u32[] values; };
@input (mode = bind, id = "cullLeaves", class = storage, access = write) block leaves { u32[] values; };
@input (mode = bind, id = "cullArgs", class = storage, access = read_write) block args { u32[] values; };
@input (mode = bind, id = "cullNodes", class = push) block params {
	u32 view; u32 viewGroup; u32 passBits; u32 drawBase; u32 flags; u32 rootCount; u32 leafCapacity; u32 reserved;
};
fn nodeWord(root: u32, word: u32) -> u32 {
	let at = (root & 2147483647u) * 12u + word;
	if (root >= 2147483648u) { return escapes.values[at]; }
	return nodes.values[at];
}
fn viewFloat(at: u32) -> f32 {
	return bitcast<f32>(views.values[at]);
}
fn viewVector(at: u32) -> f32vec3 {
	return f32vec3(viewFloat(at), viewFloat(at + 1u), viewFloat(at + 2u));
}
fn halfValue(bits: u32) -> f32 {
	if (bits < 1024u) { return f32(bits) * 0.000000059604644775390625; }
	return bitcast<f32>((bits + 114688u) << 13u);
}
fn mayBeSeen(record: u32, root: u32, centre: f32vec3, extent: f32vec3, error: f32vec3) -> bool {
	let margin = 0.0000019073486328125;
	let infinity = bitcast<f32>(2139095040u);
	let eye = viewVector(record + 4u);
	let away = abs(eye);
	let rel = centre - eye;
	let reach = extent + error;
	let slack = error.x + error.y + error.z;
	let awaySum = away.x + away.y + away.z;
	let shadow = (views.values[record + 106u] & 15u) == 1u;
	let packed = nodeWord(root, 7u);
	if (shadow) { packed = nodeWord(root, 11u); }
	let distanceBits = packed >> 16u;
	if (shadow && distanceBits == 48128u) { return false; }

	if (distanceBits != 31744u) {
		let limit = halfValue(distanceBits) * viewFloat(record + 110u);
		let wide = limit + (awaySum + limit) * margin + slack;
		let gap = max(abs(rel - viewVector(record + 100u)) - extent, f32vec3(0.0));
		if (dot(gap, gap) > wide * wide) { return false; }
	}

	let range = viewFloat(record + 99u);
	if (range != infinity) {
		let wide = range + (awaySum + range) * margin + slack;
		let gap = max(abs(rel - viewVector(record + 96u)) - extent, f32vec3(0.0));
		if (dot(gap, gap) > wide * wide) { return false; }
	}

	for (let p = 0u; p < 6u; ++p) {
		let normal = viewVector(record + 72u + p * 4u);
		let w = viewFloat(record + 75u + p * 4u);
		let size = abs(normal);
		let pad = (dot(size, away) + abs(w)) * margin;
		if (dot(normal, rel) + w + pad + dot(size, reach) < 0.0) { return false; }
	}

	return true;
}
fn append(root: u32, mask: u32) {
	let j = atomic_add(args.values[0], 1u);
	if (j < params.leafCapacity) {
		leaves.values[j * 2u] = root;
		leaves.values[j * 2u + 1u] = mask;
		let g = j + 1u;
		atomic_max(args.values[4], min(g, 65535u));
		atomic_max(args.values[5], (g + 65534u) / 65535u);
	} else {
		atomic_add(args.values[1], 1u);
	}
}
@compute (local_size = [64, 1, 1])
fn main() {
	let i = global_invocation_id.x;
	if (i < params.rootCount) {
		let root = roots.values[i];
		if ((nodeWord(root, 7u) & 511u) != 0u) {
			let viewCount = min((params.passBits >> 8u) & 63u, 32u);
			let noCull = (nodeWord(root, 11u) & 1u) != 0u;

			let low = f32vec3(
				bitcast<f32>(nodeWord(root, 4u)), bitcast<f32>(nodeWord(root, 5u)), bitcast<f32>(nodeWord(root, 6u))
			);
			let high = f32vec3(
				bitcast<f32>(nodeWord(root, 8u)), bitcast<f32>(nodeWord(root, 9u)), bitcast<f32>(nodeWord(root, 10u))
			);

			if (noCull || low.x <= high.x) {
				let centre = f32vec3(0.0);
				let extent = f32vec3(0.0);
				let error = f32vec3(0.0);

				if (!noCull) {
					let cell = s32vec3(s32(nodeWord(root, 0u)), s32(nodeWord(root, 1u)), s32(nodeWord(root, 2u)));
					let base = params.view * 128u;
					let reference = s32vec3(
						s32(views.values[base]), s32(views.values[base + 1u]), s32(views.values[base + 2u])
					);

					centre = cameraRelative(cell, (low + high) * 0.5, reference, f32vec3(0.0), 256.0);
					extent = (high - low) * 0.5;
					error = max(max(abs(low), abs(high)), abs(centre)) * 0.0000019073486328125;
				}

				let mask = 0u;
				for (let v = 0u; v < viewCount; ++v) {
					if (noCull || mayBeSeen((params.view + v) * 128u, root, centre, extent, error)) {
						mask = mask | (1u << v);
					}
				}

				if (mask != 0u) { append(root, mask); }
			}
		}
	}
}
)ASL"_asl;

	struct CullHandles {
		ResourceHandle views {};
		ResourceHandle ranges {};
		ResourceHandle roots {};
		ResourceHandle escaped {};
		ResourceHandle visibleCounts {};
		Vector<ResourceHandle> leaves {};
		Vector<ResourceHandle> args {};
	};

	class PrepareBody final :
		public PassBody {
	public:
		PrepareBody(ref<const CullHandles> handles_, const u32 batchCount_, const nmpt<const CullInputs> inputs_) :
			handles(handles_),
			batchCount(batchCount_),
			inputs(inputs_) {}

	private:
		CullHandles handles;
		u32 batchCount;
		nmpt<const CullInputs> inputs;
		/** Read at translation, after `record` returned. */
		std::array<BufferRegion, 4> regions {};

	public:
		void record(ref<PassContext> context_) override;
	};

	class CullNodesBody final :
		public PassBody {
	public:
		CullNodesBody(const u32 batch_, const nmpt<const CullInputs> inputs_) :
			batch(batch_),
			inputs(inputs_) {}

	private:
		u32 batch;
		nmpt<const CullInputs> inputs;

	public:
		void record(ref<PassContext> context_) override;
	};

	[[nodiscard]] SizeRule countRule(const u64 stride_, const StringView countName_, const u64 capacity_);
}

u64 hg::engine::render::graph::instanceCullCount(ref<const CullInputs> inputs_, const StringView name_) noexcept {
	if (name_ == cullViews) {
		return inputs_.views.size();
	}

	if (name_ == cullRoots) {
		return inputs_.roots.size();
	}

	if (name_ == cullEscapedNodes) {
		return inputs_.escaped.size();
	}

	if (name_ == cullVisible) {
		return inputs_.visibleCapacity;
	}

	return 0uLL;
}

EffectRef hg::engine::render::graph::makeCullNodesEffect() {
	return makeComputeEffect("cullNodes", { cullNodesSource });
}

void hg::engine::render::graph::declareInstanceCull(
	ref<BlockBuilder> builder_,
	const u32 batchCount_,
	const ResourceHandle blocks_,
	EffectRef nodes_,
	const nmpt<const CullInputs> inputs_
) {
	const auto buffer = [&builder_](const StringView name_, const SizeRule size_) {
		return builder_.resource(name_, BufferDesc { .size = size_ }, Lifetime::eTransient);
	};

	auto handles = CullHandles {};

	handles.views = buffer(cullViews, countRule(sizeof(ViewRecord), cullViews, maxBatchViews));
	handles.ranges = buffer(cullViewRanges, countRule(sizeof(CullViewRange), cullViews, maxBatchViews));
	handles.roots = buffer(cullRoots, countRule(sizeof(u32), cullRoots, 256uLL));
	handles.escaped = buffer(cullEscapedNodes, countRule(sizeof(CullNode), cullEscapedNodes, 16uLL));

	handles.visibleCounts = buffer(cullVisibleCounts, countRule(sizeof(VisibleCount), cullViews, maxBatchViews));

	for (auto b = 0u; b < batchCount_; ++b) {
		// the leaf and visible lists get their first write from the culling passes
		handles.leaves.push_back(
			buffer(std::format("{}{}", cullLeaves, b), countRule(sizeof(CullLeaf), cullRoots, 256uLL))
		);
		handles.args.push_back(
			buffer(std::format("{}{}", cullArgs, b), fixedSize(sizeof(CullArgs)))
		);
		std::ignore = buffer(std::format("{}{}", cullVisible, b), countRule(sizeof(VisibleInstance), cullVisible, 1024uLL));
	}

	auto prepare = builder_.pass("cull::prepare", [handles, batchCount_, inputs_] {
		return makeBody<PrepareBody>(handles, batchCount_, inputs_);
	});

	prepare.kind(PassKind::eTransfer);

	for (const auto handle : { handles.views, handles.ranges, handles.roots, handles.escaped, handles.visibleCounts }) {
		prepare.writes(handle, Access::eTransferDst);
	}

	for (const auto handle : handles.args) {
		prepare.writes(handle, Access::eTransferDst);
	}

	for (auto b = 0u; b < batchCount_; ++b) {
		auto nodes = builder_.pass("cull::nodes", [b, inputs_] {
			return makeBody<CullNodesBody>(b, inputs_);
		});

		nodes.effect(nodes_).kind(PassKind::eCompute);
		nodes.reads(blocks_, Access::eStorageRead).bind("sceneInstanceBlocks", blocks_);
		nodes.reads(handles.escaped, Access::eStorageRead).bind(cullEscapedNodes, handles.escaped);
		nodes.reads(handles.views, Access::eStorageRead).bind(cullViews, handles.views);
		nodes.reads(handles.roots, Access::eStorageRead).bind(cullRoots, handles.roots);

		nodes.writes(handles.leaves[b], Access::eStorageWrite);
		nodes.bind(cullLeaves, handles.leaves[b]);

		nodes.writes(handles.args[b], Access::eAtomic);
		nodes.bind(cullArgs, handles.args[b]);
	}
}

/**/

namespace {
	void PrepareBody::record(ref<PassContext> context_) {
		::hg::assertrt(inputs->batches.size() == batchCount);

		auto& commands = context_.commands();

		const auto upload = [&](const size_t slot_, const ResourceHandle dst_, const std::span<const std::byte> bytes_) {
			if (bytes_.empty()) {
				return;
			}

			regions[slot_] = BufferRegion { .dstOffset = 0uLL, .size = bytes_.size() };
			commands.uploadBuffer(dst_, std::span { &regions[slot_], 1uz }, bytes_);
		};

		upload(0uz, handles.views, std::as_bytes(std::span { inputs->views }));
		upload(1uz, handles.ranges, std::as_bytes(std::span { inputs->ranges }));
		upload(2uz, handles.roots, std::as_bytes(std::span { inputs->roots }));
		upload(3uz, handles.escaped, std::as_bytes(std::span { inputs->escaped }));

		if (not inputs->views.empty()) {
			commands.fillBuffer(handles.visibleCounts, 0uLL, inputs->views.size() * sizeof(VisibleCount));
		}

		// Disjoint ranges: a second fill over the first one would need a barrier inside the pass.
		constexpr auto lastGroup = sizeof(CullArgs::count) + sizeof(CullArgs::dropped) + sizeof(CullArgs::reserved) +
			2uz * sizeof(u32);
		constexpr auto tail = lastGroup + sizeof(u32);

		for (const auto args : handles.args) {
			commands.fillBuffer(args, 0uLL, lastGroup);
			commands.fillBuffer(args, lastGroup, sizeof(u32), 1u);
			commands.fillBuffer(args, tail, sizeof(CullArgs) - tail);
		}
	}

	void CullNodesBody::record(ref<PassContext> context_) {
		const auto pipeline = context_.pipeline();
		const auto rootCount = static_cast<u32>(inputs->roots.size());
		if (pipeline == nullptr || rootCount == 0u) {
			return;
		}

		const auto& views = inputs->batches[batch];

		const auto push = GpuDrivenPush {
			.view = views.firstView,
			.viewGroup = views.viewGroup,
			.pass = views.viewCount << 8u,
			.user = { rootCount, std::min(inputs->leafLimit, rootCount), 0u }
		};

		auto& commands = context_.commands();
		commands.bindPipeline(pipeline);
		commands.pushConstants(0u, std::as_bytes(std::span { &push, 1uz }));

		commands.dispatch((rootCount + 63u) / 64u, 1u, 1u);
	}

	SizeRule countRule(const u64 stride_, const StringView countName_, const u64 capacity_) {
		return SizeRule {
			.mode = SizeRule::Mode::eSceneCount,
			.bytes = 0uLL,
			.stride = stride_,
			.countName = countName_,
			.capacity = capacity_,
			.growth = 2.F
		};
	}
}
