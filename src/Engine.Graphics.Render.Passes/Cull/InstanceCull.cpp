#include "InstanceCull.hpp"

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
	struct CullHandles {
		ResourceHandle views {};
		ResourceHandle ranges {};
		ResourceHandle roots {};
		ResourceHandle escaped {};
		ResourceHandle visibleCounts {};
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

void hg::engine::render::graph::declareInstanceCull(
	ref<BlockBuilder> builder_,
	const u32 batchCount_,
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
		std::ignore = buffer(std::format("{}{}", cullLeaves, b), countRule(sizeof(CullLeaf), cullRoots, 256uLL));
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
