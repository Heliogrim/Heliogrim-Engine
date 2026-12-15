#include "pch.h"

/**/

import Engine.Common;
import Engine.Diagnostics;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;

using namespace hg;
using namespace hg::engine::render::graph;

namespace RenderGraph {
	namespace {
		struct NoBody {};

		ImageDesc image(u32 mips_ = 1u, Opt<vk::ClearValue> clear_ = None, vk::Format format_ = vk::Format::eR16G16B16A16Sfloat) {
			return ImageDesc {
				.format = format_,
				.extent = ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = math::uivec3 { 0, 0, 0 }, .scale = 1.F },
				.layers = 1,
				.mips = mips_,
				.samples = vk::SampleCountFlagBits::e1,
				.clear = clear_
			};
		}

		SizeRule fixed() {
			return SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = 256, .stride = 0, .countName = "", .capacity = 0, .growth = 1.F };
		}

		ResourceView mip(ResourceHandle handle_, u32 mip_) {
			return ResourceView {
				.handle = handle_, .mips = Range { mip_, 1u }, .layers = Range { 0u, 1u }, .aspect = vk::ImageAspectFlagBits::eColor
			};
		}

		ExpandedGraph graphOf(ref<const Declaration> decl_) {
			auto graph = ExpandedGraph {};
			graph.declaration = decl_;
			graph.live.assign(decl_.passes.size(), true);
			return graph;
		}

		Vector<ImageBarrier> imagesOf(ref<const BarrierSet> set_, ResourceHandle handle_) {
			auto result = Vector<ImageBarrier> {};
			for (const auto& barrier : set_.images) {
				if (barrier.view.handle == handle_) {
					result.push_back(barrier);
				}
			}

			return result;
		}

		bool has(vk::AccessFlags2 flags_, vk::AccessFlagBits2 bit_) {
			return static_cast<bool>(flags_ & bit_);
		}
	}

	TEST(Barrier, ColorWriteThenSampledGivesOneBarrier) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto a = builder.resource("a", image(), Lifetime::eTransient);
		builder.pass<NoBody>("p0").writes(a, Access::eColorWrite);
		builder.pass<NoBody>("p1").reads(a, Access::eSampled);
		const auto graph = graphOf(decl);
		const auto barriers = deriveBarriers(order(graph), graph);

		ASSERT_EQ(barriers.beforePass.size(), 2uz);
		ASSERT_EQ(barriers.beforePass[1].images.size(), 1uz);
		const auto& barrier = barriers.beforePass[1].images.front();
		EXPECT_EQ(barrier.srcStage, vk::PipelineStageFlagBits2::eColorAttachmentOutput);
		EXPECT_EQ(barrier.dstStage, vk::PipelineStageFlagBits2::eVertexShader | vk::PipelineStageFlagBits2::eFragmentShader);
		EXPECT_EQ(barrier.oldLayout, vk::ImageLayout::eColorAttachmentOptimal);
		EXPECT_EQ(barrier.newLayout, vk::ImageLayout::eShaderReadOnlyOptimal);
		EXPECT_TRUE(has(barrier.srcAccess, vk::AccessFlagBits2::eColorAttachmentWrite));
		EXPECT_TRUE(has(barrier.dstAccess, vk::AccessFlagBits2::eShaderSampledRead));
		EXPECT_TRUE(barriers.frameEnd.images.empty());
	}

	TEST(Barrier, ReadAfterReadGivesNoBarrier) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto a = builder.resource("a", image(), Lifetime::eTransient);
		builder.pass<NoBody>("p0").writes(a, Access::eColorWrite);
		builder.pass<NoBody>("p1").reads(a, Access::eSampled);
		builder.pass<NoBody>("p2").reads(a, Access::eSampled);
		const auto graph = graphOf(decl);
		const auto barriers = deriveBarriers(order(graph), graph);

		ASSERT_EQ(barriers.beforePass.size(), 3uz);
		EXPECT_EQ(barriers.beforePass[1].images.size(), 1uz);
		EXPECT_TRUE(barriers.beforePass[2].images.empty());
	}

	TEST(Barrier, BarriersAtSamePointMerge) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto a = builder.resource("a", image(), Lifetime::eTransient);
		const auto b = builder.resource("b", image(), Lifetime::eTransient);
		builder.pass<NoBody>("p0").writes(a, Access::eColorWrite);
		builder.pass<NoBody>("p1").writes(b, Access::eColorWrite);
		// Two accesses of the same view in one pass combine into one barrier.
		builder.pass<NoBody>("p2").reads(a, Access::eSampled).reads(a, Access::eSampled).reads(b, Access::eSampled);
		const auto graph = graphOf(decl);
		const auto barriers = deriveBarriers(order(graph), graph);

		ASSERT_EQ(barriers.beforePass.size(), 3uz);
		EXPECT_EQ(barriers.beforePass[2].images.size(), 2uz);
		EXPECT_EQ(imagesOf(barriers.beforePass[2], a).size(), 1uz);
		EXPECT_EQ(imagesOf(barriers.beforePass[2], b).size(), 1uz);
	}

	struct BufferHandoff {
		PassKind writerKind;
		Access writerAccess;
		PassKind readerKind;
		Access readerAccess;
		vk::PipelineStageFlagBits2 srcStage;
		vk::AccessFlags2 srcAccess;
		vk::PipelineStageFlagBits2 dstStage;
		vk::AccessFlags2 dstAccess;
	};

	class BarrierBufferHandoff :
		public ::testing::TestWithParam<BufferHandoff> {};

	TEST_P(BarrierBufferHandoff, TwoPassBufferBarrierIsExact) {
		const auto& p = GetParam();
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto buf = builder.resource("buf", BufferDesc { .size = fixed() }, Lifetime::eTransient);
		builder.pass<NoBody>("first").kind(p.writerKind).writes(buf, p.writerAccess);
		builder.pass<NoBody>("second").kind(p.readerKind).reads(buf, p.readerAccess);
		const auto graph = graphOf(decl);
		const auto barriers = deriveBarriers(order(graph), graph);

		ASSERT_EQ(barriers.beforePass.size(), 2uz);
		ASSERT_EQ(barriers.beforePass[1].buffers.size(), 1uz);
		const auto& barrier = barriers.beforePass[1].buffers.front();
		EXPECT_EQ(barrier.srcStage, p.srcStage);
		EXPECT_EQ(barrier.srcAccess, p.srcAccess);
		EXPECT_EQ(barrier.dstStage, p.dstStage);
		EXPECT_EQ(barrier.dstAccess, p.dstAccess);
	}

	// The scene's instance upload: only the pass that reads the buffer waits on the transfer; an unrelated pass between gets none.
	TEST(Barrier, ImportedBufferTransferWriteThenStorageReadIsExact) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		// imported like the scene's pools, so the import's initial barrier is part of what is checked
		const auto buf = builder.import(
			"buf",
			BufferDesc { .size = fixed() },
			RestingState { vk::ImageLayout::eUndefined, Access::eStorageRead }
		);
		const auto other = builder.resource("other", BufferDesc { .size = fixed() }, Lifetime::eTransient);
		builder.pass<NoBody>("upload").kind(PassKind::eTransfer).writes(buf, Access::eTransferDst);
		builder.pass<NoBody>("unrelated").kind(PassKind::eCompute).writes(other, Access::eStorageWrite);
		builder.pass<NoBody>("reader").kind(PassKind::eCompute).reads(buf, Access::eStorageRead);
		const auto graph = graphOf(decl);
		const auto barriers = deriveBarriers(order(graph), graph);

		ASSERT_EQ(barriers.beforePass.size(), 3uz);
		const auto onBuf = [&](const size_t pass_) {
			auto result = Vector<BufferBarrier> {};
			for (const auto& candidate : barriers.beforePass[pass_].buffers) {
				if (candidate.view.handle == buf) {
					result.push_back(candidate);
				}
			}
			return result;
		};
		EXPECT_TRUE(onBuf(1uz).empty());
		const auto atReader = onBuf(2uz);
		ASSERT_EQ(atReader.size(), 1uz);
		const auto& barrier = atReader.front();
		EXPECT_EQ(barrier.srcStage, vk::PipelineStageFlagBits2::eTransfer);
		EXPECT_EQ(barrier.srcAccess, vk::AccessFlagBits2::eTransferWrite);
		EXPECT_EQ(barrier.dstStage, vk::PipelineStageFlagBits2::eComputeShader);
		EXPECT_EQ(barrier.dstAccess, vk::AccessFlagBits2::eShaderStorageRead);
	}

	INSTANTIATE_TEST_SUITE_P(
		Barrier,
		BarrierBufferHandoff,
		::testing::Values(
			// compute write -> indirect read
			BufferHandoff {
				PassKind::eCompute, Access::eStorageWrite, PassKind::eGraphics, Access::eIndirectRead,
				vk::PipelineStageFlagBits2::eComputeShader, vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eShaderStorageWrite,
				vk::PipelineStageFlagBits2::eDrawIndirect, vk::AccessFlagBits2::eIndirectCommandRead
			},
			// transfer write -> compute read
			BufferHandoff {
				PassKind::eTransfer, Access::eTransferDst, PassKind::eCompute, Access::eStorageRead,
				vk::PipelineStageFlagBits2::eTransfer, vk::AccessFlagBits2::eTransferWrite,
				vk::PipelineStageFlagBits2::eComputeShader, vk::AccessFlagBits2::eShaderStorageRead
			},
			// compute write -> transfer read
			BufferHandoff {
				PassKind::eCompute, Access::eStorageWrite, PassKind::eTransfer, Access::eTransferSrc,
				vk::PipelineStageFlagBits2::eComputeShader, vk::AccessFlagBits2::eShaderStorageRead | vk::AccessFlagBits2::eShaderStorageWrite,
				vk::PipelineStageFlagBits2::eTransfer, vk::AccessFlagBits2::eTransferRead
			}
		)
	);

	TEST(Barrier, ComputeRepeatOverBufferPingPongGetsBarriersPerRound) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		auto written = std::array<ResourceHandle, 4> {};
		builder.repeat(
			4,
			[&](ref<GroupBuilder> group_, const u32 i_) {
				const auto pp = group_.pingPong("chain", BufferDesc { .size = fixed() });
				if (i_ == 0u) {
					group_.pass<NoBody>("seed").kind(PassKind::eCompute).writes(pp.read, Access::eStorageWrite);
				}

				group_.pass<NoBody>("round").kind(PassKind::eCompute).reads(pp.read, Access::eStorageRead).writes(pp.write, Access::eStorageWrite);
				written[i_] = pp.write;
			}
		);
		const auto graph = graphOf(decl);
		const auto barriers = deriveBarriers(order(graph), graph);

		ASSERT_EQ(barriers.beforePass.size(), 5uz);
		const auto on = [&](const auto& set_, const ResourceHandle handle_) {
			return std::ranges::find_if(set_.buffers, [&](const auto& b_) { return b_.view.handle == handle_; });
		};

		// Seed (writes handles[1]) -> round 0 (reads it).
		{
			const auto& set = barriers.beforePass[1];
			ASSERT_EQ(set.buffers.size(), 2uz); // RAW on the seeded buffer plus first use of the round's own target.
			const auto found = on(set, written[1]);
			ASSERT_NE(found, set.buffers.end());
			EXPECT_EQ(found->srcStage, vk::PipelineStageFlagBits2::eComputeShader);
			EXPECT_EQ(found->dstStage, vk::PipelineStageFlagBits2::eComputeShader);
			EXPECT_TRUE(has(found->srcAccess, vk::AccessFlagBits2::eShaderStorageWrite));
			EXPECT_TRUE(has(found->dstAccess, vk::AccessFlagBits2::eShaderStorageRead));
		}

		for (auto r = 1uz; r < 4uz; ++r) {
			const auto& set = barriers.beforePass[r + 1uz];
			// Read-after-write on the buffer round `r - 1` wrote, write-after-read on the one it read.
			ASSERT_EQ(set.buffers.size(), 2uz) << "round " << r;
			const auto raw = on(set, written[r - 1uz]);
			ASSERT_NE(raw, set.buffers.end()) << "round " << r;
			EXPECT_EQ(raw->srcStage, vk::PipelineStageFlagBits2::eComputeShader);
			EXPECT_EQ(raw->dstStage, vk::PipelineStageFlagBits2::eComputeShader);
			EXPECT_TRUE(has(raw->srcAccess, vk::AccessFlagBits2::eShaderStorageWrite));
			EXPECT_TRUE(has(raw->dstAccess, vk::AccessFlagBits2::eShaderStorageRead));

			const auto war = on(set, written[r]);
			ASSERT_NE(war, set.buffers.end()) << "round " << r;
			EXPECT_EQ(war->srcStage, vk::PipelineStageFlagBits2::eComputeShader);
			EXPECT_EQ(war->dstStage, vk::PipelineStageFlagBits2::eComputeShader);
			EXPECT_TRUE(has(war->dstAccess, vk::AccessFlagBits2::eShaderStorageWrite));
		}
	}

	TEST(Barrier, StorageAtomicIsReadWrite) {
		EXPECT_TRUE(has(accessOf(Access::eAtomic), vk::AccessFlagBits2::eShaderStorageRead));
		EXPECT_TRUE(has(accessOf(Access::eAtomic), vk::AccessFlagBits2::eShaderStorageWrite));
		EXPECT_TRUE(has(accessOf(Access::eStorageWrite), vk::AccessFlagBits2::eShaderStorageRead));

		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto counters = builder.resource("counters", BufferDesc { .size = fixed() }, Lifetime::eTransient);
		builder.pass<NoBody>("p0").kind(PassKind::eCompute).writes(counters, Access::eAtomic);
		builder.pass<NoBody>("p1").kind(PassKind::eCompute).writes(counters, Access::eAtomic);
		const auto graph = graphOf(decl);
		const auto barriers = deriveBarriers(order(graph), graph);

		ASSERT_EQ(barriers.beforePass.size(), 2uz);
		ASSERT_EQ(barriers.beforePass[1].buffers.size(), 1uz);
		const auto& barrier = barriers.beforePass[1].buffers.front();
		EXPECT_EQ(barrier.srcStage, vk::PipelineStageFlagBits2::eComputeShader);
		EXPECT_TRUE(has(barrier.srcAccess, vk::AccessFlagBits2::eShaderStorageWrite));
		EXPECT_TRUE(has(barrier.dstAccess, vk::AccessFlagBits2::eShaderStorageRead));
		EXPECT_TRUE(has(barrier.dstAccess, vk::AccessFlagBits2::eShaderStorageWrite));
	}

	TEST(Barrier, MipChainBarriersUseRanges) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto chain = builder.resource("chain", image(4u), Lifetime::eTransient);
		builder.pass<NoBody>("p0").writes(mip(chain, 0u), Access::eColorWrite);
		for (u32 level = 1u; level < 4u; ++level) {
			builder.pass<NoBody>("down").reads(mip(chain, level - 1u), Access::eSampled).writes(mip(chain, level), Access::eColorWrite);
		}

		const auto graph = graphOf(decl);
		const auto ordered = order(graph);
		ASSERT_EQ(ordered.size(), 4uz);
		for (u32 position = 0u; position < 4u; ++position) {
			EXPECT_EQ(ordered[position].index, position);
		}

		const auto barriers = deriveBarriers(ordered, graph);
		ASSERT_EQ(barriers.beforePass.size(), 4uz);
		for (u32 level = 1u; level < 4u; ++level) {
			const auto& images = barriers.beforePass[level].images;
			ASSERT_EQ(images.size(), 2uz);
			for (const auto& barrier : images) {
				const auto expected = barrier.oldLayout == vk::ImageLayout::eUndefined ? level : level - 1u;
				EXPECT_EQ(barrier.view.mips, (Range { expected, 1u }));
				EXPECT_EQ(barrier.view.layers, (Range { 0u, 1u }));
			}
		}
	}

	TEST(Barrier, AliasedFirstUseStartsUndefined) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto a = builder.resource("a", image(), Lifetime::eTransient);
		const auto b = builder.resource("b", image(), Lifetime::eTransient);
		builder.pass<NoBody>("p0").writes(a, Access::eColorWrite);
		builder.pass<NoBody>("p1").reads(a, Access::eSampled).writes(b, Access::eColorWrite);
		builder.pass<NoBody>("p2").reads(b, Access::eSampled);
		const auto graph = graphOf(decl);
		const auto barriers = deriveBarriers(order(graph), graph);

		ASSERT_EQ(barriers.beforePass.size(), 3uz);
		const auto first = imagesOf(barriers.beforePass[1], b);
		ASSERT_EQ(first.size(), 1uz);
		EXPECT_EQ(first.front().oldLayout, vk::ImageLayout::eUndefined);
		EXPECT_EQ(first.front().newLayout, vk::ImageLayout::eColorAttachmentOptimal);
		// The previous occupant of the aliased memory is unknown at compile time.
		EXPECT_EQ(first.front().srcStage, vk::PipelineStageFlagBits2::eAllCommands);
		EXPECT_EQ(first.front().srcAccess, vk::AccessFlagBits2::eMemoryWrite);
		EXPECT_TRUE(barriers.frameEnd.images.empty());
	}

	TEST(Barrier, PersistentReturnsToRestingState) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto history = builder.resource(
			"history",
			image(),
			Lifetime::ePersistent,
			Unwritten::eKeepLast,
			RestingState { .layout = vk::ImageLayout::eShaderReadOnlyOptimal, .access = Access::eSampled }
		);
		builder.pass<NoBody>("p0").writes(history, Access::eColorWrite);
		const auto graph = graphOf(decl);
		const auto barriers = deriveBarriers(order(graph), graph);

		ASSERT_EQ(barriers.beforePass.size(), 1uz);
		ASSERT_EQ(barriers.beforePass[0].images.size(), 1uz);
		EXPECT_EQ(barriers.beforePass[0].images.front().oldLayout, vk::ImageLayout::eShaderReadOnlyOptimal);
		ASSERT_EQ(barriers.frameEnd.images.size(), 1uz);
		const auto& back = barriers.frameEnd.images.front();
		EXPECT_EQ(back.oldLayout, vk::ImageLayout::eColorAttachmentOptimal);
		EXPECT_EQ(back.newLayout, vk::ImageLayout::eShaderReadOnlyOptimal);
		EXPECT_EQ(back.srcStage, vk::PipelineStageFlagBits2::eColorAttachmentOutput);
		EXPECT_EQ(back.dstStage, vk::PipelineStageFlagBits2::eVertexShader | vk::PipelineStageFlagBits2::eFragmentShader);
	}

	TEST(Barrier, SkippedPassKeepsBarriersValid) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto lut = builder.resource(
			"lut",
			image(),
			Lifetime::ePersistent,
			Unwritten::eKeepLast,
			RestingState { .layout = vk::ImageLayout::eGeneral, .access = Access::eStorageRead }
		);
		builder.pass<NoBody>("bake").writes(lut, Access::eColorWrite).pass().runs(RunPolicy::eOnceUntilInvalidated);
		builder.pass<NoBody>("use").reads(lut, Access::eSampled);

		auto graph = graphOf(decl);
		const auto first = deriveBarriers(order(graph), graph);
		ASSERT_EQ(first.beforePass.size(), 2uz);
		ASSERT_EQ(first.beforePass[1].images.size(), 1uz);
		EXPECT_EQ(first.beforePass[1].images.front().oldLayout, vk::ImageLayout::eColorAttachmentOptimal);

		// Frame 2: the bake pass does not run.
		graph.live[0] = false;
		const auto ordered = order(graph);
		ASSERT_EQ(ordered.size(), 1uz);
		const auto second = deriveBarriers(ordered, graph);
		ASSERT_EQ(second.beforePass.size(), 1uz);
		ASSERT_EQ(second.beforePass[0].images.size(), 1uz);
		const auto& barrier = second.beforePass[0].images.front();
		EXPECT_EQ(barrier.oldLayout, vk::ImageLayout::eGeneral);
		EXPECT_EQ(barrier.newLayout, vk::ImageLayout::eShaderReadOnlyOptimal);
		ASSERT_EQ(second.frameEnd.images.size(), 1uz);
		EXPECT_EQ(second.frameEnd.images.front().newLayout, vk::ImageLayout::eGeneral);
	}

	TEST(Barrier, AccelBuildThenReadGivesAccelBarrier) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto tlas = builder.resource("tlas", AccelDesc { .topLevel = true, .maxInstances = fixed() }, Lifetime::eTransient);
		builder.pass<NoBody>("build").kind(PassKind::eCompute).writes(tlas, Access::eAccelBuild);
		builder.pass<NoBody>("trace").kind(PassKind::eRayTracing).reads(tlas, Access::eAccelRead);
		const auto graph = graphOf(decl);
		const auto barriers = deriveBarriers(order(graph), graph);

		ASSERT_EQ(barriers.beforePass.size(), 2uz);
		ASSERT_EQ(barriers.beforePass[1].buffers.size(), 1uz);
		const auto& barrier = barriers.beforePass[1].buffers.front();
		EXPECT_EQ(barrier.srcStage, vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR);
		EXPECT_EQ(barrier.dstStage, vk::PipelineStageFlagBits2::eRayTracingShaderKHR);
		EXPECT_TRUE(has(barrier.dstAccess, vk::AccessFlagBits2::eAccelerationStructureReadKHR));
	}

	TEST(LoadStore, FirstWriterWithClearClears) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto a = builder.resource("a", image(1u, vk::ClearValue {}), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("p0").writes(a, Access::eColorWrite);
		builder.pass<NoBody>("p1").reads(a, Access::eSampled);
		const auto graph = graphOf(decl);
		const auto ops = deriveLoadStore(order(graph), graph, 0u, whole(a));

		EXPECT_EQ(ops.load, vk::AttachmentLoadOp::eClear);
		EXPECT_EQ(ops.store, vk::AttachmentStoreOp::eStore);
		EXPECT_TRUE(ops.clear.has_value());
	}

	TEST(LoadStore, AttachmentOpsClearFirstWriterAndLoadSecond) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto a = builder.resource("a", image(1u, vk::ClearValue {}), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("p0").writes(a, Access::eColorWrite);
		builder.pass<NoBody>("p1").writes(a, Access::eColorWrite);
		const auto graph = graphOf(decl);

		const auto ops = deriveAttachmentOps(order(graph), graph);

		ASSERT_EQ(ops.size(), 2uLL);
		ASSERT_EQ(ops[0].size(), 1uLL);
		ASSERT_EQ(ops[1].size(), 1uLL);
		EXPECT_EQ(ops[0][0].ops.load, vk::AttachmentLoadOp::eClear);
		EXPECT_TRUE(ops[0][0].ops.clear.has_value());
		EXPECT_EQ(ops[1][0].ops.load, vk::AttachmentLoadOp::eLoad);
	}

	TEST(LoadStore, LastUseOfTransientDoesNotStore) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto a = builder.resource("a", image(), Lifetime::eTransient);
		builder.pass<NoBody>("p0").writes(a, Access::eColorWrite);
		builder.pass<NoBody>("p1").writes(a, Access::eColorWrite);
		const auto graph = graphOf(decl);
		const auto ordered = order(graph);

		const auto first = deriveLoadStore(ordered, graph, 0u, whole(a));
		EXPECT_EQ(first.load, vk::AttachmentLoadOp::eDontCare);
		EXPECT_EQ(first.store, vk::AttachmentStoreOp::eStore);

		const auto last = deriveLoadStore(ordered, graph, 1u, whole(a));
		EXPECT_EQ(last.load, vk::AttachmentLoadOp::eLoad);
		EXPECT_EQ(last.store, vk::AttachmentStoreOp::eDontCare);
	}

	TEST(LoadStore, PersistentFirstWriterClearsWithoutKeepLast) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto target = builder.resource(
			"target",
			image(1u, vk::ClearValue {}),
			Lifetime::ePersistent,
			Unwritten::eError,
			RestingState { .layout = vk::ImageLayout::eShaderReadOnlyOptimal, .access = Access::eSampled }
		);
		builder.pass<NoBody>("p0").writes(target, Access::eColorWrite);
		builder.pass<NoBody>("p1").writes(target, Access::eColorWrite);
		const auto graph = graphOf(decl);

		EXPECT_EQ(deriveLoadStore(order(graph), graph, 0u, whole(target)).load, vk::AttachmentLoadOp::eClear);
		EXPECT_EQ(deriveLoadStore(order(graph), graph, 1u, whole(target)).load, vk::AttachmentLoadOp::eLoad);
	}

	TEST(LoadStore, PersistentFirstWriterLoads) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto history = builder.resource(
			"history",
			image(1u, vk::ClearValue {}),
			Lifetime::ePersistent,
			Unwritten::eKeepLast,
			RestingState { .layout = vk::ImageLayout::eShaderReadOnlyOptimal, .access = Access::eSampled }
		);
		builder.pass<NoBody>("p0").writes(history, Access::eColorWrite);
		const auto graph = graphOf(decl);
		const auto ops = deriveLoadStore(order(graph), graph, 0u, whole(history));

		EXPECT_EQ(ops.load, vk::AttachmentLoadOp::eLoad);
		EXPECT_EQ(ops.store, vk::AttachmentStoreOp::eStore);
		EXPECT_FALSE(ops.clear.has_value());
	}

	TEST(Barrier, SameLayoutReadInOtherStageSettlesAtFrameEnd) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto lut = builder.resource(
			"lut",
			image(),
			Lifetime::ePersistent,
			Unwritten::eKeepLast,
			RestingState { .layout = vk::ImageLayout::eGeneral, .access = Access::eStorageRead }
		);
		builder.pass<NoBody>("use").kind(PassKind::eCompute).reads(lut, Access::eStorageRead);
		const auto graph = graphOf(decl);
		const auto barriers = deriveBarriers(order(graph), graph);

		// Next frame's first writer waits only on the resting stage, so the compute read must be chained into it.
		ASSERT_EQ(barriers.frameEnd.images.size(), 1uz);
		const auto& back = barriers.frameEnd.images.front();
		EXPECT_EQ(back.oldLayout, vk::ImageLayout::eGeneral);
		EXPECT_EQ(back.newLayout, vk::ImageLayout::eGeneral);
		EXPECT_TRUE(static_cast<bool>(back.srcStage & vk::PipelineStageFlagBits2::eComputeShader));
		EXPECT_EQ(back.dstStage, vk::PipelineStageFlagBits2::eVertexShader | vk::PipelineStageFlagBits2::eFragmentShader);
	}

	TEST(Barrier, PersistentWithoutRestingStateIsError) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto lut = builder.resource("lut", image(), Lifetime::ePersistent, Unwritten::eKeepLast);
		const auto hzb = builder.resource("hzb", image(), Lifetime::eHistory, Unwritten::eKeepLast);
		builder.pass<NoBody>("p0").writes(lut, Access::eColorWrite).pass().writes(hzb, Access::eColorWrite);

		const auto diags = validate(graphOf(decl));
		ASSERT_EQ(
			std::ranges::count_if(diags, [](const auto& d_) { return d_.code() != nullptr && d_.code()->key == "missing-resting-state"; }),
			2
		);
		EXPECT_EQ(engine::diag::formatCode(diags[0].code()->code), "RG0010");
	}

	TEST(Barrier, WholeViewBarrierAspectMatchesFormat) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient);
		const auto depth = builder.resource("depth", image(1u, None, vk::Format::eD32Sfloat), Lifetime::eTransient);
		const auto both = builder.resource("both", image(1u, None, vk::Format::eD24UnormS8Uint), Lifetime::eTransient);
		const auto stencil = builder.resource("stencil", image(1u, None, vk::Format::eS8Uint), Lifetime::eTransient);
		builder.pass<NoBody>("p0").writes(color, Access::eColorWrite).pass().writes(depth, Access::eDepthWrite).pass().writes(
				both,
				Access::eDepthWrite
			).pass()
			.writes(stencil, Access::eDepthWrite);
		// whole() and the equivalent narrowed view still collapse into one barrier.
		builder.pass<NoBody>("p1").reads(color, Access::eSampled).reads(mip(color, 0u), Access::eSampled);
		const auto graph = graphOf(decl);
		const auto barriers = deriveBarriers(order(graph), graph);

		ASSERT_EQ(barriers.beforePass.size(), 2uz);
		const auto aspectOf = [&](ResourceHandle handle_) {
			const auto images = imagesOf(barriers.beforePass[0], handle_);
			return images.size() == 1uz ? images.front().view.aspect : vk::ImageAspectFlags {};
		};
		EXPECT_EQ(aspectOf(color), vk::ImageAspectFlagBits::eColor);
		EXPECT_EQ(aspectOf(depth), vk::ImageAspectFlagBits::eDepth);
		EXPECT_EQ(aspectOf(both), vk::ImageAspectFlagBits::eDepth | vk::ImageAspectFlagBits::eStencil);
		EXPECT_EQ(aspectOf(stencil), vk::ImageAspectFlagBits::eStencil);

		const auto reads = imagesOf(barriers.beforePass[1], color);
		ASSERT_EQ(reads.size(), 1uz);
		EXPECT_EQ(reads.front().view.aspect, vk::ImageAspectFlagBits::eColor);
	}

	TEST(Barrier, DepthOnlyViewOfDepthStencilCoversBothAspects) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto both = builder.resource("both", image(1u, None, vk::Format::eD24UnormS8Uint), Lifetime::eTransient);
		auto depthOnly = whole(both);
		depthOnly.aspect = vk::ImageAspectFlagBits::eDepth;
		builder.pass<NoBody>("p0").writes(depthOnly, Access::eDepthWrite);
		builder.pass<NoBody>("p1").reads(depthOnly, Access::eSampled);
		const auto graph = graphOf(decl);
		const auto barriers = deriveBarriers(order(graph), graph);

		ASSERT_EQ(barriers.beforePass.size(), 2uz);
		for (const auto& set : barriers.beforePass) {
			const auto images = imagesOf(set, both);
			ASSERT_EQ(images.size(), 1uz);
			EXPECT_EQ(images.front().view.aspect, vk::ImageAspectFlagBits::eDepth | vk::ImageAspectFlagBits::eStencil);
		}
	}

	TEST(Barrier, StorageWriteDominatesLayout) {
		EXPECT_EQ(layoutOf(AccessFlags { Access::eSampled } | Access::eStorageWrite), vk::ImageLayout::eGeneral);
		EXPECT_EQ(layoutOf(AccessFlags { Access::eSampled } | Access::eAtomic), vk::ImageLayout::eGeneral);
	}

	TEST(Barrier, OverlappingViewsInOnePassGiveOneTransition) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto chain = builder.resource("chain", image(2u), Lifetime::eTransient);
		builder.pass<NoBody>("p0").reads(whole(chain), Access::eSampled).writes(mip(chain, 0u), Access::eColorWrite);
		const auto graph = graphOf(decl);
		const auto barriers = deriveBarriers(order(graph), graph);

		ASSERT_EQ(barriers.beforePass.size(), 1uz);
		const auto images = imagesOf(barriers.beforePass[0], chain);
		ASSERT_EQ(images.size(), 2uz);
		// Sampled and colour-written at once needs GENERAL; the only-sampled mip stays read-only.
		EXPECT_EQ(images[0].view.mips, (Range { 0u, 1u }));
		EXPECT_EQ(images[0].newLayout, vk::ImageLayout::eGeneral);
		EXPECT_EQ(images[1].view.mips, (Range { 1u, 1u }));
		EXPECT_EQ(images[1].newLayout, vk::ImageLayout::eShaderReadOnlyOptimal);
	}

	TEST(Barrier, DepthReadAndWriteInOnePassStayAttachmentOptimal) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto depth = builder.resource("depth", image(1u, None, vk::Format::eD32Sfloat), Lifetime::eTransient);
		builder.pass<NoBody>("p0").reads(whole(depth), Access::eDepthRead).writes(whole(depth), Access::eDepthWrite);
		const auto graph = graphOf(decl);
		const auto barriers = deriveBarriers(order(graph), graph);

		ASSERT_EQ(barriers.beforePass.size(), 1uz);
		const auto images = imagesOf(barriers.beforePass[0], depth);
		ASSERT_EQ(images.size(), 1uz);
		// The rendering scope binds the attachment layout (VUID-vkCmdBeginRendering-pRenderingInfo-09588), so no GENERAL.
		EXPECT_EQ(images.front().newLayout, vk::ImageLayout::eDepthStencilAttachmentOptimal);
	}

	TEST(Barrier, UntouchedSubresourcesAreNotTransitioned) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		auto desc = image(2u);
		desc.layers = 2u;
		const auto array = builder.resource("array", desc, Lifetime::eTransient);
		// Mip 0 of every layer and layer 0 of every mip overlap at (0, 0) and bound the whole image, but (1, 1) stays untouched.
		auto top = whole(array);
		top.mips = Range { 0u, 1u };
		auto first = whole(array);
		first.layers = Range { 0u, 1u };
		builder.pass<NoBody>("p0").reads(top, Access::eSampled).writes(first, Access::eColorWrite);
		const auto graph = graphOf(decl);
		const auto barriers = deriveBarriers(order(graph), graph);

		ASSERT_EQ(barriers.beforePass.size(), 1uz);
		const auto images = imagesOf(barriers.beforePass[0], array);
		ASSERT_FALSE(images.empty());
		const auto covers = [](const ImageBarrier& b_, const u32 mip_, const u32 layer_) {
			return b_.view.mips.first <= mip_ && mip_ < b_.view.mips.first + b_.view.mips.count
				&& b_.view.layers.first <= layer_ && layer_ < b_.view.layers.first + b_.view.layers.count;
		};
		EXPECT_TRUE(std::ranges::none_of(images, [&](const auto& b_) { return covers(b_, 1u, 1u); }));
		for (const auto [mip, layer] : { std::pair { 0u, 0u }, std::pair { 0u, 1u }, std::pair { 1u, 0u } }) {
			EXPECT_EQ(std::ranges::count_if(images, [&](const auto& b_) { return covers(b_, mip, layer); }), 1) << mip << "," << layer;
		}
	}

	TEST(LoadStore, ReadOnlyAttachmentStoresNone) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto depth = builder.resource("depth", image(1u, None, vk::Format::eD32Sfloat), Lifetime::eTransient);
		builder.pass<NoBody>("prepass").writes(depth, Access::eDepthWrite);
		builder.pass<NoBody>("opaque").reads(depth, Access::eDepthRead);
		builder.pass<NoBody>("ssao").reads(depth, Access::eSampled);
		const auto graph = graphOf(decl);
		const auto ops = deriveLoadStore(order(graph), graph, 1u, whole(depth));

		EXPECT_EQ(ops.load, vk::AttachmentLoadOp::eLoad);
		EXPECT_EQ(ops.store, vk::AttachmentStoreOp::eNone);
	}
}
