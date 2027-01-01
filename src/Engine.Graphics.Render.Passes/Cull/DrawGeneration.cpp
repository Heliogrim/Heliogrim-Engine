#include "DrawGeneration.hpp"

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
	constexpr auto viewSource = R"ASL(
@input (mode = bind, id = "cullViewRanges", class = storage, access = read) block ranges { u32[] values; };
@input (mode = bind, id = "drawGeneration", class = push) block params {
	u32 view; u32 viewGroup; u32 phase; u32 drawBase; u32 flags; u32 drawCountLimit; u32 reserved0; u32 reserved1;
};
)ASL"_asl;

	// A slot belongs to the last bin that starts at or before it.
	constexpr auto binSource = R"ASL(
@input (mode = bind, id = "drawBins", class = storage, access = read) block bins { u32[] values; };
fn binOf(range: u32, slot: u32) -> u32 {
	let low = ranges.values[range + 9u];
	let count = ranges.values[range + 10u];
	for (let i = 0u; i < 32u && count > 1u; ++i) {
		let middle = count / 2u;
		if (bins.values[(low + middle) * 4u] <= slot) {
			low = low + middle;
			count = count - middle;
		} else {
			count = middle;
		}
	}

	return low;
}
fn binCountAt(range: u32, bin: u32) -> u32 {
	let base = bins.values[ranges.values[range + 9u] * 4u + 2u];
	return ranges.values[range + 11u] + bins.values[bin * 4u + 2u] - base;
}
)ASL"_asl;

	// Inclusive sums over the 256 threads of a group. ASL has no barrier for buffers, so threads share workgroup memory.
	constexpr auto scanSource = R"ASL(
workgroup pairSums: u32[256];
workgroup usedSums: u32[256];
fn groupScan(t: u32) {
	barrier();
	for (let step = 0u; step < 8u; ++step) {
		let offset = 1u << step;
		let pairsBefore = 0u;
		let usedBefore = 0u;
		if (t >= offset) {
			pairsBefore = pairSums[t - offset];
			usedBefore = usedSums[t - offset];
		}

		barrier();
		pairSums[t] = pairSums[t] + pairsBefore;
		usedSums[t] = usedSums[t] + usedBefore;
		barrier();
	}
}
)ASL"_asl;

	// One group per 1024 slots, four per thread: the pairs and non-empty slots of the group, and how many non-empty
	// slots of the group lie before each bin that starts in it.
	constexpr auto startsSource = R"ASL(
@input (mode = bind, id = "cullSlotCounts", class = storage, access = read) block slotCounts { u32[] values; };
@input (mode = bind, id = "drawGroupSums", class = storage, access = write) block groupSums { u32[] values; };
@input (mode = bind, id = "drawBinStarts", class = storage, access = write) block binStarts { u32[] values; };
@compute (local_size = [256, 1, 1])
fn main() {
	let range = params.view * 16u;
	let slotFirst = ranges.values[range + 3u];
	let slotCount = ranges.values[range + 4u];
	let countFirst = ranges.values[range + 5u];
	let t = local_invocation_index;
	let base = workgroup_id.x * 1024u + t * 4u;

	let pairs = 0u;
	let used = 0u;
	for (let j = 0u; j < 4u; ++j) {
		if (base + j < slotCount) {
			let count = slotCounts.values[countFirst + base + j];
			pairs = pairs + count;
			if (count != 0u) { used = used + 1u; }
		}
	}

	pairSums[t] = pairs;
	usedSums[t] = used;
	groupScan(t);

	if (t == 255u) {
		let at = (ranges.values[range + 8u] + workgroup_id.x) * 2u;
		groupSums.values[at] = pairSums[t];
		groupSums.values[at + 1u] = usedSums[t];
	}

	if (base < slotCount) {
		let before = usedSums[t] - used;
		let bin = binOf(range, slotFirst + base);
		for (let j = 0u; j < 4u; ++j) {
			if (base + j < slotCount) {
				let slot = slotFirst + base + j;
				if (slot >= bins.values[bin * 4u] + bins.values[bin * 4u + 1u]) { bin = bin + 1u; }
				if (slot == bins.values[bin * 4u]) { binStarts.values[binCountAt(range, bin)] = before; }
				if (slotCounts.values[countFirst + base + j] != 0u) { before = before + 1u; }
			}
		}
	}
}
)ASL"_asl;

	// One group per view: turns the group sums into the sums before each group, and ends the phase.
	constexpr auto sumsSource = R"ASL(
@input (mode = bind, id = "cullDrawCursors", class = storage, access = read) block cursors { u32[] values; };
@input (mode = bind, id = "drawGroupSums", class = storage, access = read_write) block groupSums { u32[] values; };
@input (mode = bind, id = "drawPhases", class = storage, access = read_write) block phases { u32[] values; };
@input (mode = bind, id = "drawScatterArgs", class = storage, access = write) block args { u32[] values; };
@compute (local_size = [256, 1, 1])
fn main() {
	let range = params.view * 16u;
	let groups = (ranges.values[range + 4u] + 1023u) / 1024u;
	let chunk = (groups + 255u) / 256u;
	let t = local_invocation_index;
	let first = ranges.values[range + 8u];

	let pairs = 0u;
	let used = 0u;
	for (let i = 0u; i < 16u; ++i) {
		let group = t * chunk + i;
		if (i < chunk && group < groups) {
			pairs = pairs + groupSums.values[(first + group) * 2u];
			used = used + groupSums.values[(first + group) * 2u + 1u];
		}
	}

	pairSums[t] = pairs;
	usedSums[t] = used;
	groupScan(t);

	let pairsBefore = pairSums[t] - pairs;
	let usedBefore = usedSums[t] - used;
	for (let i = 0u; i < 16u; ++i) {
		let group = t * chunk + i;
		if (i < chunk && group < groups) {
			let at = (first + group) * 2u;
			let groupPairs = groupSums.values[at];
			let groupUsed = groupSums.values[at + 1u];
			groupSums.values[at] = pairsBefore;
			groupSums.values[at + 1u] = usedBefore;
			pairsBefore = pairsBefore + groupPairs;
			usedBefore = usedBefore + groupUsed;
		}
	}

	if (t == 255u) {
		let total = pairSums[t];
		let start = (params.view * 3u + params.phase) * 4u;
		let end = start + 4u;
		let pairEnd = min(cursors.values[params.view * 8u], ranges.values[range + 1u]);
		// a cursor that went back must not wrap into billions of scatter threads
		if (pairEnd < phases.values[start]) { pairEnd = phases.values[start]; }

		let marked = cursors.values[params.view * 8u + 3u];
		let appended = pairEnd - phases.values[start];

		phases.values[end] = pairEnd;
		phases.values[end + 1u] = phases.values[start + 1u] + total;
		phases.values[end + 2u] = marked;
		let fault = 0u;
		if (total != appended - (marked - phases.values[start + 2u])) { fault = 1u; }
		phases.values[end + 3u] = fault;

		let rows = (appended + 63u) / 64u;
		args.values[params.view * 4u] = min(rows, 65535u);
		args.values[params.view * 4u + 1u] = (rows + 65534u) / 65535u;
		args.values[params.view * 4u + 2u] = 1u;
		args.values[params.view * 4u + 3u] = appended;
	}
}
)ASL"_asl;

	// The groups of the first step again: the first record of every slot, the commands of a bin without gaps, and its
	// draw counts, written by the thread of its last slot.
	constexpr auto commandsSource = R"ASL(
@input (mode = bind, id = "cullSlotCounts", class = storage, access = read) block slotCounts { u32[] values; };
@input (mode = bind, id = "sceneDrawSlots", class = storage, access = read) block slots { u32[] values; };
@input (mode = bind, id = "geometrySections", class = storage, access = read) block sections { u32[] values; };
@input (mode = bind, id = "drawGroupSums", class = storage, access = read) block groupSums { u32[] values; };
@input (mode = bind, id = "drawBinStarts", class = storage, access = read) block binStarts { u32[] values; };
@input (mode = bind, id = "drawPhases", class = storage, access = read) block phases { u32[] values; };
@input (mode = bind, id = "drawSlotFirsts", class = storage, access = write) block slotFirsts { u32[] values; };
@input (mode = bind, id = "drawCommands", class = storage, access = write) block commands { u32[] values; };
@input (mode = bind, id = "drawCounts", class = storage, access = write) block drawCounts { u32[] values; };
fn usedBeforeBin(range: u32, bin: u32) -> u32 {
	let group = ranges.values[range + 8u] + (bins.values[bin * 4u] - ranges.values[range + 3u]) / 1024u;
	return groupSums.values[group * 2u + 1u] + binStarts.values[binCountAt(range, bin)];
}
fn writeCounts(at: u32, capacity: u32, used: u32) {
	let parts = (capacity - 1u) / params.drawCountLimit + 1u;
	for (let i = 0u; i < parts; ++i) {
		let before = i * params.drawCountLimit;
		let count = 0u;
		if (used > before) { count = min(used - before, params.drawCountLimit); }
		drawCounts.values[at + i] = count;
	}
}
@compute (local_size = [256, 1, 1])
fn main() {
	let range = params.view * 16u;
	let slotFirst = ranges.values[range + 3u];
	let slotCount = ranges.values[range + 4u];
	let countFirst = ranges.values[range + 5u];
	let t = local_invocation_index;
	let base = workgroup_id.x * 1024u + t * 4u;

	let pairs = 0u;
	let used = 0u;
	for (let j = 0u; j < 4u; ++j) {
		if (base + j < slotCount) {
			let count = slotCounts.values[countFirst + base + j];
			pairs = pairs + count;
			if (count != 0u) { used = used + 1u; }
		}
	}

	pairSums[t] = pairs;
	usedSums[t] = used;
	groupScan(t);

	if (base < slotCount) {
		let group = (ranges.values[range + 8u] + workgroup_id.x) * 2u;
		let recordFirst = ranges.values[range] + phases.values[(params.view * 3u + params.phase) * 4u + 1u];
		let record = recordFirst + groupSums.values[group] + pairSums[t] - pairs;
		let before = groupSums.values[group + 1u] + usedSums[t] - used;

		let bin = binOf(range, slotFirst + base);
		let binBefore = usedBeforeBin(range, bin);
		for (let j = 0u; j < 4u; ++j) {
			if (base + j < slotCount) {
				let slot = slotFirst + base + j;
				if (slot >= bins.values[bin * 4u] + bins.values[bin * 4u + 1u]) {
					bin = bin + 1u;
					binBefore = usedBeforeBin(range, bin);
				}

				let count = slotCounts.values[countFirst + base + j];
				slotFirsts.values[countFirst + base + j] = record;
				if (count != 0u) {
					let section = slots.values[slot * 2u] * 4u;
					let at = (countFirst + bins.values[bin * 4u] - slotFirst + before - binBefore) * 5u;
					commands.values[at] = sections.values[section + 1u];
					commands.values[at + 1u] = count;
					commands.values[at + 2u] = sections.values[section];
					commands.values[at + 3u] = sections.values[section + 2u];
					commands.values[at + 4u] = record;
					before = before + 1u;
					record = record + count;
				}

				let capacity = bins.values[bin * 4u + 1u];
				if (slot + 1u == bins.values[bin * 4u] + capacity) {
					writeCounts(binCountAt(range, bin), capacity, before - binBefore);
				}
			}
		}
	}
}
)ASL"_asl;

	constexpr auto scatterEndSource = R"ASL(
fn stopsAtEnd() -> bool { return true; }
)ASL"_asl;

	// Only for tests.
	constexpr auto scatterNoEndSource = R"ASL(
fn stopsAtEnd() -> bool { return false; }
)ASL"_asl;

	// The bounds of the phase keep entries of other phases and stale ones out.
	constexpr auto scatterSource = R"ASL(
@input (mode = bind, id = "cullPairs", class = storage, access = read) block pairs { u32[] values; };
@input (mode = bind, id = "drawPhases", class = storage, access = read) block phases { u32[] values; };
@input (mode = bind, id = "sceneDrawSlots", class = storage, access = read) block slots { u32[] values; };
@input (mode = bind, id = "drawSlotFirsts", class = storage, access = read) block slotFirsts { u32[] values; };
@input (mode = bind, id = "drawRecords", class = storage, access = write) block records { u32[] values; };
@compute (local_size = [64, 1, 1])
fn main() {
	let range = params.view * 16u;
	let start = (params.view * 3u + params.phase) * 4u;
	let thread = (workgroup_id.y * 65535u + workgroup_id.x) * 64u + local_invocation_index;
	let index = phases.values[start] + thread;

	if (index < phases.values[start + 4u] || !stopsAtEnd()) {
		let at = (ranges.values[range] + index) * 4u;
		let slot = pairs.values[at + 2u];
		if (slot != 4294967295u) {
			let first = slotFirsts.values[ranges.values[range + 5u] + slot - ranges.values[range + 3u]];
			let record = first + pairs.values[at + 3u];
			if (record < ranges.values[range] + ranges.values[range + 1u]) {
				records.values[record * 3u] = pairs.values[at];
				records.values[record * 3u + 1u] = slots.values[slot * 2u];
				records.values[record * 3u + 2u] = pairs.values[at + 1u];
			}
		}
	}
}
)ASL"_asl;

	enum class DrawStep : u8 {
		eStarts,
		eSums,
		eCommands,
		eScatter
	};

	constexpr auto scatterArgsStride = u64 { 4u * sizeof(u32) };

	class DrawPrepareBody final :
		public PassBody {
	public:
		DrawPrepareBody(const ResourceHandle bins_, const ResourceHandle phaseEnds_, const nmpt<const CullInputs> inputs_) :
			bins(bins_),
			phaseEnds(phaseEnds_),
			inputs(inputs_) {}

	private:
		ResourceHandle bins;
		ResourceHandle phaseEnds;
		nmpt<const CullInputs> inputs;
		/** Read at translation, after `record` returned. */
		BufferRegion region {};

	public:
		void record(ref<PassContext> context_) override;
	};

	/** One dispatch per view of the batch. */
	class DrawStepBody final :
		public PassBody {
	public:
		DrawStepBody(
			const DrawStep step_,
			const u32 batch_,
			const u32 phase_,
			const ResourceHandle args_,
			const nmpt<const CullInputs> inputs_
		) :
			step(step_),
			batch(batch_),
			phase(phase_),
			args(args_),
			inputs(inputs_) {}

	private:
		DrawStep step;
		u32 batch;
		u32 phase;
		ResourceHandle args;
		nmpt<const CullInputs> inputs;

	public:
		void record(ref<PassContext> context_) override;
	};
}

u64 hg::engine::render::graph::drawGenerationCount(ref<const CullInputs> inputs_, const StringView name_) noexcept {
	if (name_ == drawBins) {
		return inputs_.drawBins.size();
	}

	if (name_ == drawGroupSums) {
		return inputs_.groupCapacity;
	}

	if (name_ == drawCounts) {
		return inputs_.drawCountCapacity;
	}

	return 0uLL;
}

DrawEffects hg::engine::render::graph::makeDrawEffects(const DrawGuard removed_) {
	const auto open = removed_ == DrawGuard::eScatterEnd;
	return DrawEffects {
		.starts = makeComputeEffect("drawScanStarts", { viewSource, binSource, scanSource, startsSource }),
		.sums = makeComputeEffect("drawScanSums", { viewSource, scanSource, sumsSource }),
		.commands = makeComputeEffect("drawScanCommands", { viewSource, binSource, scanSource, commandsSource }),
		.scatter = makeComputeEffect(
			open ? "drawScatterNoEnd" : "drawScatter",
			{ viewSource, open ? scatterNoEndSource : scatterEndSource, scatterSource }
		)
	};
}

DrawBuffers hg::engine::render::graph::declareDrawBuffers(
	ref<BlockBuilder> builder_,
	const u32 batchCount_,
	const u32 phaseCount_,
	const nmpt<const CullInputs> inputs_
) {
	::hg::assertrt(phaseCount_ <= maxDrawPhases);

	const auto buffer = [&builder_](const StringView name_, const SizeRule size_) {
		return builder_.resource(name_, BufferDesc { .size = size_ }, Lifetime::eTransient);
	};

	auto buffers = DrawBuffers {};
	buffers.bins = buffer(drawBins, cullCountRule(sizeof(DrawBin), drawBins, 64uLL));
	buffers.phaseEnds = buffer(drawPhases, cullCountRule(sizeof(DrawPhaseEnds), cullViews, maxBatchViews));

	for (auto b = 0u; b < batchCount_; ++b) {
		buffers.records.push_back(
			buffer(std::format("{}{}", drawRecords, b), cullCountRule(sizeof(DrawRecord), cullPairs, 1024uLL))
		);
	}

	for (auto p = 0u; p < phaseCount_; ++p) {
		const auto perPhase = [&buffer, p](const StringView name_, const SizeRule size_) {
			return buffer(std::format("{}{}", name_, p), size_);
		};

		buffers.phases.push_back(
			DrawPhaseBuffers {
				.slotFirsts = perPhase(drawSlotFirsts, cullCountRule(sizeof(u32), cullSlotCounts, 1024uLL)),
				.commands = perPhase(drawCommands, cullCountRule(sizeof(DrawCommand), cullSlotCounts, 1024uLL)),
				.counts = perPhase(drawCounts, cullCountRule(sizeof(u32), drawCounts, 64uLL)),
				.groupSums = perPhase(drawGroupSums, cullCountRule(2uLL * sizeof(u32), drawGroupSums, 64uLL)),
				.binStarts = perPhase(drawBinStarts, cullCountRule(sizeof(u32), drawCounts, 64uLL)),
				.scatterArgs = perPhase(drawScatterArgs, cullCountRule(scatterArgsStride, cullViews, maxBatchViews))
			}
		);
	}

	auto prepare = builder_.pass("cmd::prepare", [bins = buffers.bins, ends = buffers.phaseEnds, inputs_] {
		return makeBody<DrawPrepareBody>(bins, ends, inputs_);
	});

	prepare.kind(PassKind::eTransfer);
	prepare.writes(buffers.bins, Access::eTransferDst);
	prepare.writes(buffers.phaseEnds, Access::eTransferDst);

	return buffers;
}

void hg::engine::render::graph::declareDrawGeneration(
	ref<BlockBuilder> builder_,
	const u32 batch_,
	const u32 phase_,
	ref<const CullOutputs> cull_,
	ref<const DrawTables> tables_,
	ref<const DrawBuffers> buffers_,
	ref<const DrawEffects> effects_,
	const nmpt<const CullInputs> inputs_
) {
	const auto& phase = buffers_.phases[phase_];

	const auto pass = [&](const StringView name_, const DrawStep step_, ref<const EffectRef> effect_) {
		auto step = builder_.pass(name_, [step_, batch_, phase_, args = phase.scatterArgs, inputs_] {
			return makeBody<DrawStepBody>(step_, batch_, phase_, args, inputs_);
		});

		step.effect(effect_).kind(PassKind::eCompute);
		step.reads(cull_.ranges, Access::eStorageRead).bind(cullViewRanges, cull_.ranges);
		return step;
	};

	const auto read = [](auto& pass_, const StringView id_, const ResourceHandle handle_) {
		pass_.reads(handle_, Access::eStorageRead).bind(id_, handle_);
	};

	const auto write = [](auto& pass_, const StringView id_, const ResourceHandle handle_, const Access access_) {
		pass_.writes(handle_, access_);
		pass_.bind(id_, handle_);
	};

	auto starts = pass("cmd::scan", DrawStep::eStarts, effects_.starts);
	read(starts, drawBins, buffers_.bins);
	read(starts, cullSlotCounts, cull_.slotCounts);
	write(starts, drawGroupSums, phase.groupSums, Access::eStorageWrite);
	write(starts, drawBinStarts, phase.binStarts, Access::eStorageWrite);

	auto sums = pass("cmd::scan", DrawStep::eSums, effects_.sums);
	read(sums, cullDrawCursors, cull_.cursors);
	// read and written, which only `eAtomic` declares
	write(sums, drawGroupSums, phase.groupSums, Access::eAtomic);
	write(sums, drawPhases, buffers_.phaseEnds, Access::eAtomic);
	write(sums, drawScatterArgs, phase.scatterArgs, Access::eStorageWrite);

	auto commands = pass("cmd::scan", DrawStep::eCommands, effects_.commands);
	read(commands, drawBins, buffers_.bins);
	read(commands, cullSlotCounts, cull_.slotCounts);
	read(commands, "sceneDrawSlots", tables_.drawSlots);
	read(commands, "geometrySections", tables_.geometrySections);
	read(commands, drawGroupSums, phase.groupSums);
	read(commands, drawBinStarts, phase.binStarts);
	read(commands, drawPhases, buffers_.phaseEnds);
	write(commands, drawSlotFirsts, phase.slotFirsts, Access::eStorageWrite);
	write(commands, drawCommands, phase.commands, Access::eStorageWrite);
	write(commands, drawCounts, phase.counts, Access::eStorageWrite);

	auto scatter = pass("cmd::scatter", DrawStep::eScatter, effects_.scatter);
	scatter.reads(phase.scatterArgs, Access::eIndirectRead);
	read(scatter, cullPairs, cull_.pairs[batch_]);
	read(scatter, drawPhases, buffers_.phaseEnds);
	read(scatter, "sceneDrawSlots", tables_.drawSlots);
	read(scatter, drawSlotFirsts, phase.slotFirsts);
	write(scatter, drawRecords, buffers_.records[batch_], Access::eStorageWrite);
}

/**/

namespace {
	void DrawPrepareBody::record(ref<PassContext> context_) {
		auto& commands = context_.commands();
		if (not inputs->views.empty()) {
			commands.fillBuffer(phaseEnds, 0uLL, inputs->views.size() * sizeof(DrawPhaseEnds));
		}

		const auto bytes = std::as_bytes(std::span { inputs->drawBins });
		if (not bytes.empty()) {
			region = BufferRegion { .dstOffset = 0uLL, .size = bytes.size() };
			commands.uploadBuffer(bins, std::span { &region, 1uz }, bytes);
		}
	}

	void DrawStepBody::record(ref<PassContext> context_) {
		const auto pipeline = context_.pipeline();
		if (pipeline == nullptr) {
			return;
		}

		auto& commands = context_.commands();
		commands.bindPipeline(pipeline);

		const auto& views = inputs->batches[batch];
		for (auto view = views.firstView; view < views.firstView + views.viewCount; ++view) {
			const auto groups = scanGroups(inputs->ranges[view].slotCount);
			if (groups == 0u && (step == DrawStep::eStarts || step == DrawStep::eCommands)) {
				continue;
			}

			const auto push = GpuDrivenPush {
				.view = view,
				.viewGroup = views.viewGroup,
				.pass = phase,
				.user = { inputs->drawCountLimit, 0u, 0u }
			};
			commands.pushConstants(0u, std::as_bytes(std::span { &push, 1uz }));

			if (step == DrawStep::eScatter) {
				const auto buffer = context_.buffer(args);
				commands.dispatchIndirect(
					IndirectBufferView::forDispatch(buffer.buffer, buffer.size, view * scatterArgsStride)
				);

			} else {
				commands.dispatch(step == DrawStep::eSums ? 1u : groups, 1u, 1u);
			}
		}
	}
}
