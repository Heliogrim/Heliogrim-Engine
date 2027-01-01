#include "InstanceCull.hpp"

#include <Engine.Graphics.Render.Passes/ShaderStage.hpp>

import Engine.Accel.Lang;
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
	// Prepended to both cull shaders, so node and instance culling cannot drift apart.
	// 1.9073486328125e-6 is the `margin` of the host culling.
	constexpr auto cullViewSource = R"ASL(
@input (mode = bind, id = "sceneInstanceBlocks", class = storage, access = read) block nodes { u32[] values; };
@input (mode = bind, id = "cullEscapedNodes", class = storage, access = read) block escapes { u32[] values; };
@input (mode = bind, id = "cullViews", class = storage, access = read) block views { u32[] values; };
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
fn beyondDistance(record: u32, rel: f32vec3, extent: f32vec3, error: f32vec3, limit: f32) -> bool {
	let margin = 0.0000019073486328125;
	let away = abs(viewVector(record + 4u));
	let slack = error.x + error.y + error.z;
	let awaySum = away.x + away.y + away.z;
	let wide = limit + (awaySum + limit) * margin + slack;
	let gap = max(abs(rel - viewVector(record + 100u)) - extent, f32vec3(0.0));
	return dot(gap, gap) > wide * wide;
}
fn insideVolume(record: u32, rel: f32vec3, extent: f32vec3, error: f32vec3) -> bool {
	let margin = 0.0000019073486328125;
	let infinity = bitcast<f32>(2139095040u);
	let away = abs(viewVector(record + 4u));
	let reach = extent + error;
	let slack = error.x + error.y + error.z;
	let awaySum = away.x + away.y + away.z;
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
)ASL"_asl;

	// The cell size 256 mirrors `cell::defaultLeafSize`.
	constexpr auto cullNodesSource = R"ASL(
@input (mode = bind, id = "cullRoots", class = storage, access = read) block roots { u32[] values; };
@input (mode = bind, id = "cullLeaves", class = storage, access = write) block leaves { u32[] values; };
@input (mode = bind, id = "cullArgs", class = storage, access = read_write) block args { u32[] values; };
@input (mode = bind, id = "cullNodes", class = push) block params {
	u32 view; u32 viewGroup; u32 passBits; u32 drawBase; u32 flags; u32 rootCount; u32 leafCapacity; u32 reserved;
};
fn halfValue(bits: u32) -> f32 {
	if (bits < 1024u) { return f32(bits) * 0.000000059604644775390625; }
	return bitcast<f32>((bits + 114688u) << 13u);
}
fn mayBeSeen(record: u32, root: u32, centre: f32vec3, extent: f32vec3, error: f32vec3) -> bool {
	let rel = centre - viewVector(record + 4u);

	let shadow = (views.values[record + 106u] & 15u) == 1u;
	let packed = nodeWord(root, 7u);
	if (shadow) { packed = nodeWord(root, 11u); }
	let distanceBits = packed >> 16u;
	if (shadow && distanceBits == 48128u) { return false; }

	if (distanceBits != 31744u) {
		let limit = halfValue(distanceBits) * viewFloat(record + 110u);
		if (beyondDistance(record, rel, extent, error, limit)) { return false; }
	}

	return insideVolume(record, rel, extent, error);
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
					error = max(abs(low), abs(high), abs(centre)) * 0.0000019073486328125;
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

	// Put in front of cullInstancesSource; without checks no binding and no memory access is added.
	constexpr auto cullNoChecksSource = R"ASL(
fn reject(view: u32, reason: u32) { return; }
fn checkUnique(view: u32, slot: u32, wordsPerView: u32) { return; }
fn sectionFits(view: u32, section: u32, sectionCount: u32) -> bool { return true; }
)ASL"_asl;

	// Ranks come after the item reservation, so no slot counts a pair without items. Only tests turn that around.
	constexpr auto cullOrderSource = R"ASL(
fn ranksFirst() -> bool { return false; }
)ASL"_asl;

	constexpr auto cullWrongOrderSource = R"ASL(
fn ranksFirst() -> bool { return true; }
)ASL"_asl;

	// A reason is the member index in CullCounters. The word bound keeps a wrong instanceCount inside its view.
	constexpr auto cullCountSource = R"ASL(
@input (mode = bind, id = "cullCounters", class = storage, access = read_write) block counters { u32[] values; };
@input (mode = bind, id = "cullSeen", class = storage, access = read_write) block seenBits { u32[] values; };
fn reject(view: u32, reason: u32) {
	atomic_add(counters.values[view * 8u + reason], 1u);
}
fn sectionFits(view: u32, section: u32, sectionCount: u32) -> bool {
	if (section < sectionCount) { return true; }

	atomic_add(counters.values[view * 8u + 6u], 1u);
	return false;
}
fn checkUnique(view: u32, slot: u32, wordsPerView: u32) {
	let word = slot / 32u;
	if (word < wordsPerView) {
		let bit = 1u << (slot % 32u);
		let old = atomic_or(seenBits.values[view * wordsPerView + word], bit);
		if ((old & bit) != 0u) { atomic_add(counters.values[view * 8u + 5u], 1u); }
	}
}
)ASL"_asl;

	// The cell size 256 mirrors `cell::defaultLeafSize`.
	constexpr auto cullInstancesSource = R"ASL(
@input (mode = bind, id = "sceneInstanceTransform", class = storage, access = read) block transforms { u32[] values; };
@input (mode = bind, id = "sceneInstanceRefs", class = storage, access = read) block refs { u32[] values; };
@input (mode = bind, id = "sceneEscapedInstances", class = storage, access = read) block escapedSlots { u32[] values; };
@input (mode = bind, id = "geometryEntries", class = storage, access = read) block geometries { u32[] values; };
@input (mode = bind, id = "geometrySections", class = storage, access = read) block sections { u32[] values; };
@input (mode = bind, id = "geometryCullClasses", class = storage, access = read) block geoClasses { u32[] values; };
@input (mode = bind, id = "sceneCullClasses", class = storage, access = read) block cullClasses { u32[] values; };
@input (mode = bind, id = "sceneSlotIndex", class = storage, access = read) block slotIndex { u32[] values; };
@input (mode = bind, id = "sceneSlotBins", class = storage, access = read) block slotBins { u32[] values; };
@input (mode = bind, id = "cullViewRanges", class = storage, access = read) block ranges { u32[] values; };
@input (mode = bind, id = "cullLeaves", class = storage, access = read) block leaves { u32[] values; };
@input (mode = bind, id = "cullArgs", class = storage, access = read) block args { u32[] values; };
@input (mode = bind, id = "cullDrawCursors", class = storage, access = read_write) block cursors { u32[] values; };
@input (mode = bind, id = "cullSlotCounts", class = storage, access = read_write) block slotCounts { u32[] values; };
@input (mode = bind, id = "cullPairs", class = storage, access = write) block pairs { u32[] values; };
@input (mode = bind, id = "cullInstances", class = push) block params {
	u32 view; u32 viewGroup; u32 passBits; u32 drawBase; u32 flags; u32 leafCapacity; u32 geometryCount; u32 wordsPerView;
};
fn transformRow(at: u32) -> f32vec4 {
	return f32vec4(
		bitcast<f32>(transforms.values[at]), bitcast<f32>(transforms.values[at + 1u]),
		bitcast<f32>(transforms.values[at + 2u]), bitcast<f32>(transforms.values[at + 3u])
	);
}
fn geometryVector(at: u32) -> f32vec3 {
	return f32vec3(
		bitcast<f32>(geometries.values[at]), bitcast<f32>(geometries.values[at + 1u]),
		bitcast<f32>(geometries.values[at + 2u])
	);
}
fn selectLod(geometry: u32, projectedSize: f32, lodScale: f32, lodBias: f32) -> u32 {
	return 0u;
}
// The draw slot plus one, 0 without one. The hash mirrors `slotHash`.
fn findSlot(section: u32, bin: u32, capacity: u32) -> u32 {
	let hash = (section * 2654435761u) ^ (bin * 2246822519u);
	hash = hash ^ (hash >> 15u);
	hash = hash * 3266489917u;
	hash = hash ^ (hash >> 13u);

	for (let i = 0u; i < capacity; ++i) {
		let at = ((hash + i) & (capacity - 1u)) * 3u;
		let next = slotIndex.values[at + 2u];
		if (next == 0u) { return 0u; }
		if (slotIndex.values[at] == section && slotIndex.values[at + 1u] == bin) { return next; }
	}

	return 0u;
}
// Each step runs only if the one before fit, so a slot never counts a pair that is not drawn.
fn emitSection(view: u32, instance: u32, section: u32, materialSlot: u32, flipped: u32, shadow: bool) {
	let range = view * 16u;
	let cursor = view * 8u;
	if (!sectionFits(view, section, ranges.values[range + 12u])) { return; }

	let bins = 0u;
	if (materialSlot < ranges.values[range + 7u]) { bins = slotBins.values[materialSlot]; }
	let bin = ((bins & 65535u) << 1u) | flipped;
	if (shadow) { bin = ((bins >> 16u) << 1u) | flipped | 2147483648u; }

	let found = findSlot(section, bin, ranges.values[range + 6u]);
	if (found == 0u) {
		atomic_add(cursors.values[cursor + 4u], 1u);
		return;
	}

	let p = atomic_add(cursors.values[cursor], 1u);
	if (p >= ranges.values[range + 1u]) {
		atomic_add(cursors.values[cursor + 2u], 1u);
		return;
	}

	let at = (ranges.values[range] + p) * 4u;
	pairs.values[at] = instance;

	let slot = found - 1u;
	let count = ranges.values[range + 5u] + slot - ranges.values[range + 3u];
	let rank = 0u;
	if (ranksFirst()) { rank = atomic_add(slotCounts.values[count], 1u); }

	let itemBase = 4294967295u;
	if (!shadow) {
		let indexCount = sections.values[section * 4u + 1u];
		let items = indexCount / 384u;
		if (indexCount % 384u != 0u) { items = items + 1u; }

		let capacity = ranges.values[range + 2u];
		itemBase = atomic_add(cursors.values[cursor + 1u], items);
		if (items > capacity || itemBase > capacity - items) {
			pairs.values[at + 1u] = 4294967295u;
			pairs.values[at + 2u] = 4294967295u;
			pairs.values[at + 3u] = 0u;
			atomic_add(cursors.values[cursor + 3u], 1u);
			return;
		}
	}

	if (!ranksFirst()) { rank = atomic_add(slotCounts.values[count], 1u); }

	pairs.values[at + 1u] = itemBase;
	pairs.values[at + 2u] = slot;
	pairs.values[at + 3u] = rank;
}
fn emit(view: u32, instance: u32, lod: u32, shadow: bool) {
	let geometry = refs.values[instance * 8u] * 16u;
	let materialBase = refs.values[instance * 8u + 1u];
	let flipped = (refs.values[instance * 8u + 2u] >> 3u) & 1u;
	let sectionCount = geometries.values[geometry + 11u];
	let firstSection = geometries.values[geometry + 12u];

	for (let k = 0u; k < sectionCount; ++k) {
		emitSection(view, instance, firstSection + k, materialBase + k, flipped, shadow);
	}
}
fn cullInstance(slot: u32, indirect: bool, leafMask: u32) {
	let at = slot * 8u;
	let geometry = refs.values[at];
	let flags = refs.values[at + 2u];
	let viewCount = min((params.passBits >> 8u) & 63u, 32u);
	if ((flags & 1u) == 0u || geometry >= params.geometryCount) {
		// an escaped instance in a direct block belongs to another node
		if (indirect || (flags & 16u) == 0u) {
			for (let v = 0u; v < viewCount; ++v) {
				if ((leafMask & (1u << v)) != 0u) { reject(params.view + v, 0u); }
			}
		}

		return;
	}

	if (!indirect && (flags & 16u) != 0u) { return; }

	let layers = refs.values[at + 4u];
	let mask = 0u;
	for (let v = 0u; v < viewCount; ++v) {
		if ((leafMask & (1u << v)) != 0u) {
			let record = (params.view + v) * 128u;
			let shadow = (views.values[record + 106u] & 15u) == 1u;
			let casts = !shadow || (flags & 2u) != 0u;
			let included = (layers & views.values[record + 108u]) != 0u;
			if (casts && included && (layers & views.values[record + 109u]) == 0u) {
				mask = mask | (1u << v);
			} else {
				let reason = 1u;
				if (!casts) { reason = 0u; }
				reject(params.view + v, reason);
			}
		}
	}

	if (mask == 0u) { return; }

	let row0 = transformRow(slot * 16u);
	let row1 = transformRow(slot * 16u + 4u);
	let row2 = transformRow(slot * 16u + 8u);

	let geometryLow = geometryVector(geometry * 16u + 4u);
	let geometryHigh = geometryVector(geometry * 16u + 8u);

	let x = spanOf(row0, geometryLow, geometryHigh);
	let y = spanOf(row1, geometryLow, geometryHigh);
	let z = spanOf(row2, geometryLow, geometryHigh);
	let low = f32vec3(x.x, y.x, z.x);
	let high = f32vec3(x.y, y.y, z.y);

	let cell = s32vec3(
		s32(transforms.values[slot * 16u + 12u]), s32(transforms.values[slot * 16u + 13u]),
		s32(transforms.values[slot * 16u + 14u])
	);
	let base = params.view * 128u;
	let reference = s32vec3(s32(views.values[base]), s32(views.values[base + 1u]), s32(views.values[base + 2u]));

	let centre = cameraRelative(cell, (low + high) * 0.5, reference, f32vec3(0.0), 256.0);
	let extent = (high - low) * 0.5;
	let error = max(abs(low), abs(high), abs(centre)) * 0.0000019073486328125;
	let radius = length(extent);

	let cls = (geoClasses.values[geometry / 4u] >> ((geometry % 4u) * 8u)) & 255u;
	let maxDistance = bitcast<f32>(cullClasses.values[cls * 4u]);
	let minScreenSize = bitcast<f32>(cullClasses.values[cls * 4u + 1u]);
	let shadowMaxDistance = bitcast<f32>(cullClasses.values[cls * 4u + 2u]);
	let lodBias = bitcast<f32>(cullClasses.values[cls * 4u + 3u]);

	for (let v = 0u; v < viewCount; ++v) {
		if ((mask & (1u << v)) != 0u) {
			let record = (params.view + v) * 128u;
			let viewFlags = views.values[record + 106u];
			let rel = centre - viewVector(record + 4u);

			let distanceLimit = maxDistance;
			if ((viewFlags & 15u) == 1u) { distanceLimit = shadowMaxDistance; }

			let seen = true;
			if (distanceLimit > 0.0) {
				seen = !beyondDistance(record, rel, extent, error, distanceLimit * viewFloat(record + 110u));
			}

			if (!seen) { reject(params.view + v, 2u); }
			if (seen) {
				seen = insideVolume(record, rel, extent, error);
				if (!seen) { reject(params.view + v, 3u); }
			}

			if (seen) {
				let projected = radius * viewFloat(record + 103u);

				let divisor = 1.0;
				let inside = false;
				if ((viewFlags & 64u) == 0u) {
					divisor = length(rel);
					inside = divisor <= radius;
				}

				if (inside || projected >= minScreenSize * viewFloat(record + 111u) * divisor) {
					let projectedSize = projected / max(divisor, 0.000001);
					let lod = selectLod(geometry, projectedSize, viewFloat(record + 112u), lodBias);

					checkUnique(params.view + v, slot, params.wordsPerView);
					emit(params.view + v, slot, lod, (viewFlags & 15u) == 1u);
				} else {
					reject(params.view + v, 4u);
				}
			}
		}
	}
}
@compute (local_size = [128, 1, 1])
fn main() {
	let n = min(args.values[0], params.leafCapacity);
	let i = workgroup_id.y * 65535u + workgroup_id.x;
	if (i < n) {
		let node = leaves.values[i * 2u];
		let mask = leaves.values[i * 2u + 1u];
		let count = nodeWord(node, 7u) & 511u;
		let first = nodeWord(node, 3u);
		let indirect = (nodeWord(node, 11u) & 2u) != 0u;

		for (let j = 0u; j < 2u; ++j) {
			let entry = local_invocation_id.x + j * 128u;
			if (entry < count) {
				let slot = first + entry;
				if (indirect) { slot = escapedSlots.values[first + entry]; }

				cullInstance(slot, indirect, mask);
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
		ResourceHandle cursors {};
		ResourceHandle slotCounts {};
		CullChecks checks = CullChecks::eNone;
		/** Both only with `CullChecks::eCount`. */
		ResourceHandle counters {};
		ResourceHandle seen {};
		Vector<ResourceHandle> leaves {};
		Vector<ResourceHandle> args {};
		Vector<ResourceHandle> pairs {};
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

	class CullInstancesBody final :
		public PassBody {
	public:
		CullInstancesBody(const u32 batch_, const ResourceHandle args_, const nmpt<const CullInputs> inputs_) :
			batch(batch_),
			args(args_),
			inputs(inputs_) {}

	private:
		u32 batch;
		ResourceHandle args;
		nmpt<const CullInputs> inputs;

	public:
		void record(ref<PassContext> context_) override;
	};

	[[nodiscard]] u32 leafCapacityOf(ref<const CullInputs> inputs_) noexcept;

	[[nodiscard]] u32 seenWordsOf(ref<const CullInputs> inputs_) noexcept;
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

	if (name_ == cullPairs) {
		return inputs_.pairCapacity;
	}

	if (name_ == cullSlotCounts) {
		return inputs_.slotCountCapacity;
	}

	if (name_ == cullCounters) {
		return inputs_.views.size();
	}

	if (name_ == cullSeen) {
		return static_cast<u64>(inputs_.views.size()) * seenWordsOf(inputs_);
	}

	return 0uLL;
}

SizeRule hg::engine::render::graph::cullCountRule(
	const u64 stride_,
	const StringView countName_,
	const u64 capacity_
) {
	return SizeRule {
		.mode = SizeRule::Mode::eSceneCount,
		.bytes = 0uLL,
		.stride = stride_,
		.countName = countName_,
		.capacity = capacity_,
		.growth = 2.F
	};
}

EffectRef hg::engine::render::graph::makeCullNodesEffect() {
	return makeComputeEffect("cullNodes", { cullViewSource, cullNodesSource });
}

EffectRef hg::engine::render::graph::makeCullInstancesEffect(const CullChecks checks_, const DrawGuard removed_) {
	const auto counted = checks_ == CullChecks::eCount;
	const auto wrongOrder = removed_ == DrawGuard::eItemsBeforeRank;
	return makeComputeEffect(
		wrongOrder ? "cullInstancesWrongOrder" : counted ? "cullInstancesCounted" : "cullInstances",
		{
			cullViewSource,
			counted ? cullCountSource : cullNoChecksSource,
			wrongOrder ? cullWrongOrderSource : cullOrderSource,
			spanOfSource,
			cullInstancesSource
		}
	);
}

CullOutputs hg::engine::render::graph::declareInstanceCull(
	ref<BlockBuilder> builder_,
	const u32 batchCount_,
	ref<const CullSceneTables> tables_,
	EffectRef nodes_,
	EffectRef instances_,
	const nmpt<const CullInputs> inputs_,
	const CullChecks checks_
) {
	const auto buffer = [&builder_](const StringView name_, const SizeRule size_) {
		return builder_.resource(name_, BufferDesc { .size = size_ }, Lifetime::eTransient);
	};

	auto handles = CullHandles {};

	handles.views = buffer(cullViews, cullCountRule(sizeof(ViewRecord), cullViews, maxBatchViews));
	handles.ranges = buffer(cullViewRanges, cullCountRule(sizeof(CullViewRange), cullViews, maxBatchViews));
	handles.roots = buffer(cullRoots, cullCountRule(sizeof(u32), cullRoots, 256uLL));
	handles.escaped = buffer(cullEscapedNodes, cullCountRule(sizeof(CullNode), cullEscapedNodes, 16uLL));

	handles.cursors = buffer(cullDrawCursors, cullCountRule(sizeof(DrawCursor), cullViews, maxBatchViews));
	handles.slotCounts = buffer(cullSlotCounts, cullCountRule(sizeof(u32), cullSlotCounts, 1024uLL));

	handles.checks = checks_;
	if (checks_ == CullChecks::eCount) {
		handles.counters = buffer(cullCounters, cullCountRule(sizeof(CullCounters), cullCounters, maxBatchViews));
		handles.seen = buffer(cullSeen, cullCountRule(sizeof(u32), cullSeen, 1024uLL));
	}

	for (auto b = 0u; b < batchCount_; ++b) {
		// the leaf and pair lists get their first write from the culling passes
		handles.leaves.push_back(
			buffer(std::format("{}{}", cullLeaves, b), cullCountRule(sizeof(CullLeaf), cullRoots, 256uLL))
		);
		handles.args.push_back(
			buffer(std::format("{}{}", cullArgs, b), fixedSize(sizeof(CullArgs)))
		);
		handles.pairs.push_back(
			buffer(std::format("{}{}", cullPairs, b), cullCountRule(sizeof(DrawPair), cullPairs, 1024uLL))
		);
	}

	auto prepare = builder_.pass("cull::prepare", [handles, batchCount_, inputs_] {
		return makeBody<PrepareBody>(handles, batchCount_, inputs_);
	});

	prepare.kind(PassKind::eTransfer);

	for (const auto handle : {
		handles.views, handles.ranges, handles.roots, handles.escaped, handles.cursors, handles.slotCounts
	}) {
		prepare.writes(handle, Access::eTransferDst);
	}

	for (const auto handle : handles.args) {
		prepare.writes(handle, Access::eTransferDst);
	}

	if (checks_ == CullChecks::eCount) {
		prepare.writes(handles.counters, Access::eTransferDst);
		prepare.writes(handles.seen, Access::eTransferDst);
	}

	for (auto b = 0u; b < batchCount_; ++b) {
		auto nodes = builder_.pass("cull::nodes", [b, inputs_] {
			return makeBody<CullNodesBody>(b, inputs_);
		});

		nodes.effect(nodes_).kind(PassKind::eCompute);
		nodes.reads(tables_.blocks, Access::eStorageRead).bind("sceneInstanceBlocks", tables_.blocks);
		nodes.reads(handles.escaped, Access::eStorageRead).bind(cullEscapedNodes, handles.escaped);
		nodes.reads(handles.views, Access::eStorageRead).bind(cullViews, handles.views);
		nodes.reads(handles.roots, Access::eStorageRead).bind(cullRoots, handles.roots);

		nodes.writes(handles.leaves[b], Access::eStorageWrite);
		nodes.bind(cullLeaves, handles.leaves[b]);

		nodes.writes(handles.args[b], Access::eAtomic);
		nodes.bind(cullArgs, handles.args[b]);

		auto instances = builder_.pass("cull::instances", [b, args = handles.args[b], inputs_] {
			return makeBody<CullInstancesBody>(b, args, inputs_);
		});

		instances.effect(instances_).kind(PassKind::eCompute);

		const auto read = [&instances](const StringView id_, const ResourceHandle handle_) {
			instances.reads(handle_, Access::eStorageRead).bind(id_, handle_);
		};

		read("sceneInstanceBlocks", tables_.blocks);
		read("sceneInstanceTransform", tables_.transforms);
		read("sceneInstanceRefs", tables_.refs);
		read("sceneEscapedInstances", tables_.escapedInstances);

		read("geometryEntries", tables_.geometryEntries);
		read("geometrySections", tables_.geometrySections);
		read("geometryCullClasses", tables_.geometryClasses);
		read("sceneCullClasses", tables_.cullClasses);
		read("sceneSlotIndex", tables_.slotIndex);
		read("sceneSlotBins", tables_.slotBins);

		read(cullViews, handles.views);
		read(cullViewRanges, handles.ranges);
		read(cullEscapedNodes, handles.escaped);
		read(cullLeaves, handles.leaves[b]);

		// the dispatch and the shader both read the arguments, so one read names both
		instances.reads(handles.args[b], AccessFlags { Access::eIndirectRead } | Access::eStorageRead);
		instances.bind(cullArgs, handles.args[b]);

		instances.writes(handles.cursors, Access::eAtomic);
		instances.bind(cullDrawCursors, handles.cursors);

		instances.writes(handles.slotCounts, Access::eAtomic);
		instances.bind(cullSlotCounts, handles.slotCounts);

		instances.writes(handles.pairs[b], Access::eStorageWrite);
		instances.bind(cullPairs, handles.pairs[b]);

		if (checks_ == CullChecks::eCount) {
			instances.writes(handles.counters, Access::eAtomic);
			instances.bind(cullCounters, handles.counters);

			instances.writes(handles.seen, Access::eAtomic);
			instances.bind(cullSeen, handles.seen);
		}
	}

	return CullOutputs {
		.ranges = handles.ranges,
		.cursors = handles.cursors,
		.slotCounts = handles.slotCounts,
		.pairs = std::move(handles.pairs)
	};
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
			commands.fillBuffer(handles.cursors, 0uLL, inputs->views.size() * sizeof(DrawCursor));
			if (inputs->slotCountCapacity != 0u) {
				commands.fillBuffer(handles.slotCounts, 0uLL, u64 { inputs->slotCountCapacity } * sizeof(u32));
			}
			if (handles.checks == CullChecks::eCount) {
				commands.fillBuffer(handles.counters, 0uLL, inputs->views.size() * sizeof(CullCounters));
				if (seenWordsOf(*inputs) != 0u) {
					commands.fillBuffer(handles.seen, 0uLL, instanceCullCount(*inputs, cullSeen) * sizeof(u32));
				}
			}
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
			.user = { rootCount, leafCapacityOf(*inputs), 0u }
		};

		auto& commands = context_.commands();
		commands.bindPipeline(pipeline);
		commands.pushConstants(0u, std::as_bytes(std::span { &push, 1uz }));

		commands.dispatch((rootCount + 63u) / 64u, 1u, 1u);
	}

	void CullInstancesBody::record(ref<PassContext> context_) {
		const auto pipeline = context_.pipeline();
		if (pipeline == nullptr) {
			return;
		}

		const auto& views = inputs->batches[batch];

		const auto push = GpuDrivenPush {
			.view = views.firstView,
			.viewGroup = views.viewGroup,
			.pass = views.viewCount << 8u,
			.user = { leafCapacityOf(*inputs), inputs->geometryCount, seenWordsOf(*inputs) }
		};

		auto& commands = context_.commands();
		commands.bindPipeline(pipeline);
		commands.pushConstants(0u, std::as_bytes(std::span { &push, 1uz }));

		const auto buffer = context_.buffer(args);
		commands.dispatchIndirect(
			IndirectBufferView::forDispatch(buffer.buffer, buffer.size, __builtin_offsetof(CullArgs, groups))
		);
	}

	u32 leafCapacityOf(ref<const CullInputs> inputs_) noexcept {
		return std::min(inputs_.leafLimit, static_cast<u32>(inputs_.roots.size()));
	}

	u32 seenWordsOf(ref<const CullInputs> inputs_) noexcept {
		return inputs_.instanceCount / 32u + (inputs_.instanceCount % 32u != 0u ? 1u : 0u);
	}
}
