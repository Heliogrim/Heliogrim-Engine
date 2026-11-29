#include "pch.h"

/**/

import Engine.Common;
import Engine.Diagnostics;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;

using namespace hg::engine::render::graph;
using namespace hg;

namespace RenderGraph {
	namespace {
		struct NoBody {};

		ImageDesc image(u32 mips_ = 1u, Opt<vk::ClearValue> clear_ = None) {
			return ImageDesc {
				.format = vk::Format::eR16G16B16A16Sfloat,
				.extent = ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = math::uivec3 { 0, 0, 0 }, .scale = 1.F },
				.layers = 1,
				.mips = mips_,
				.samples = vk::SampleCountFlagBits::e1,
				.clear = clear_
			};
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

		ImageDesc layered(u32 layers_) {
			auto desc = image();
			desc.layers = layers_;
			return desc;
		}

		ResourceView layer(ResourceHandle handle_, u32 layer_) {
			return ResourceView {
				.handle = handle_, .mips = Range { 0u, 1u }, .layers = Range { layer_, 1u }, .aspect = vk::ImageAspectFlagBits::eColor
			};
		}

		bool hasSwitchCycle(ref<const Declaration> decl_) {
			return std::ranges::any_of(
				validate(graphOf(decl_)),
				[](const auto& d_) {
					return d_.code() != nullptr && d_.code()->key == "switch-interleave" && d_.message().find("alpha") != String::npos &&
						d_.message().find("beta") != String::npos;
				}
			);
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

		bool hasCode(ref<const Vector<engine::diag::Diagnostic>> diags_, StringView key_) {
			return std::ranges::any_of(diags_, [&](const auto& d_) { return d_.code() != nullptr && d_.code()->key == key_; });
		}

		bool hasEdge(ref<const ExpandedGraph> graph_, u32 from_, u32 to_) {
			return std::ranges::any_of(edges(graph_), [&](const auto& e_) { return e_.from.index == from_ && e_.to.index == to_; });
		}

		u32 positionOf(ref<const Vector<PassHandle>> ordered_, u32 pass_) {
			return static_cast<u32>(std::ranges::find_if(ordered_, [&](const auto& p_) { return p_.index == pass_; }) - ordered_.begin());
		}

		bool hasAction(ref<const Vector<UnwrittenAction>> actions_, ResourceHandle handle_, Unwritten policy_) {
			return std::ranges::any_of(actions_, [&](const auto& a_) { return a_.resource == handle_ && a_.policy == policy_; });
		}

		/** low writes `color`, the high branch runs `high_`, then resolve samples it. */
		template <typename High>
		Declaration joinedSwitch(Lifetime lifetime_, Unwritten unwritten_, High&& high_) {
			auto decl = Declaration {};
			auto builder = BlockBuilder { decl };
			const auto color = builder.resource("color", image(), lifetime_, unwritten_);
			builder.switch_("quality", 2u)
				.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("low").writes(color, Access::eColorWrite); })
				.branch(1u, [&](ref<GroupBuilder> group_) { high_(group_, color); });
			builder.pass<NoBody>("resolve").reads(color, Access::eSampled);
			return decl;
		}
	}

	TEST(Switch, EachBranchExitsInJoinState) {
		const auto decl = joinedSwitch(
			Lifetime::eTransient,
			Unwritten::eError,
			[](ref<GroupBuilder> group_, ResourceHandle color_) {
				group_.pass<NoBody>("high").kind(PassKind::eCompute).writes(color_, Access::eStorageWrite);
			}
		);
		const auto graph = graphOf(decl);
		const auto ranges = buildSwitchRanges(order(graph), graph);

		ASSERT_EQ(ranges.size(), 1uz);
		ASSERT_EQ(ranges[0].branchExit.size(), 2uz);
		EXPECT_EQ(ranges[0].branchPasses[0].count, 1u);
		EXPECT_EQ(ranges[0].branchPasses[1].count, 1u);
		for (const auto& exit : ranges[0].branchExit) {
			const auto images = imagesOf(exit, ResourceHandle { 0u });
			ASSERT_EQ(images.size(), 1uz);
			EXPECT_EQ(images[0].newLayout, vk::ImageLayout::eShaderReadOnlyOptimal);
			EXPECT_EQ(images[0].dstStage, vk::PipelineStageFlagBits2::eVertexShader | vk::PipelineStageFlagBits2::eFragmentShader);
		}

		EXPECT_EQ(imagesOf(ranges[0].branchExit[0], ResourceHandle { 0u })[0].oldLayout, vk::ImageLayout::eColorAttachmentOptimal);
		EXPECT_EQ(imagesOf(ranges[0].branchExit[1], ResourceHandle { 0u })[0].oldLayout, vk::ImageLayout::eGeneral);
	}

	TEST(Switch, UnwrittenClearInsertsClearWhenBranchOff) {
		const auto decl = joinedSwitch(Lifetime::eTransient, Unwritten::eClear, [](ref<GroupBuilder>, ResourceHandle) {});
		const auto graph = graphOf(decl);
		const auto ranges = buildSwitchRanges(order(graph), graph);

		ASSERT_EQ(ranges.size(), 1uz);
		EXPECT_TRUE(ranges[0].unwritten[0].empty());
		EXPECT_TRUE(hasAction(ranges[0].unwritten[1], ResourceHandle { 0u }, Unwritten::eClear));
		EXPECT_EQ(ranges[0].branchPasses[1].count, 0u);
	}

	TEST(Switch, UnwrittenSkipReadersDisablesReader) {
		const auto decl = joinedSwitch(Lifetime::eTransient, Unwritten::eSkipReaders, [](ref<GroupBuilder>, ResourceHandle) {});
		const auto graph = graphOf(decl);
		const auto ranges = buildSwitchRanges(order(graph), graph);

		EXPECT_TRUE(validate(graph).empty());
		ASSERT_EQ(ranges.size(), 1uz);
		EXPECT_TRUE(ranges[0].unwritten[0].empty());
		EXPECT_TRUE(hasAction(ranges[0].unwritten[1], ResourceHandle { 0u }, Unwritten::eSkipReaders));
		ASSERT_EQ(ranges[0].unwritten[1].size(), 1uz);
		const auto& readers = ranges[0].unwritten[1][0].readers;
		ASSERT_EQ(readers.size(), 1uz);
		EXPECT_EQ(readers[0].index, 1u);
	}

	TEST(Switch, KeepLastOnTransientIsRejected) {
		const auto decl = joinedSwitch(Lifetime::eTransient, Unwritten::eKeepLast, [](ref<GroupBuilder>, ResourceHandle) {});
		const auto diags = validate(graphOf(decl));

		ASSERT_EQ(diags.size(), 1uz);
		EXPECT_EQ(engine::diag::formatCode(diags[0].code()->code), "RG0011");
		EXPECT_TRUE(hasCode(diags, "invalid-unwritten-policy"));
	}

	TEST(Switch, OptimiseKeepsSwitchBranchesContiguous) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient, Unwritten::eClear);
		const auto mask = builder.resource("mask", image(), Lifetime::eTransient, Unwritten::eClear);
		builder.switch_("quality", 2u)
			.branch(
				0u,
				[&](ref<GroupBuilder> group_) {
					group_.pass<NoBody>("draw").writes(color, Access::eColorWrite);
					group_.pass<NoBody>("sample").reads(color, Access::eSampled).writes(mask, Access::eColorWrite);
				}
			)
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("other").writes(color, Access::eColorWrite); });
		builder.pass<NoBody>("resolve").reads(color, Access::eSampled);
		const auto graph = graphOf(decl);
		auto ordered = order(graph);
		optimise(ordered, graph);

		// Cost alone would pick draw, other, sample: color stays an attachment across draw and other.
		ASSERT_EQ(ordered.size(), 4uz);
		EXPECT_EQ(ordered[0].index, 0u);
		EXPECT_EQ(ordered[1].index, 1u);
		EXPECT_EQ(ordered[2].index, 2u);
		const auto ranges = buildSwitchRanges(ordered, graph);
		ASSERT_EQ(ranges.size(), 1uz);
		EXPECT_EQ(ranges[0].branchPasses[0].count, 2u);
		EXPECT_EQ(ranges[0].branchPasses[1].first, 2u);
	}

	TEST(Switch, FanInRunsOnce) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto a = builder.resource("a", image(), Lifetime::eTransient);
		const auto b = builder.resource("b", image(), Lifetime::eTransient);
		builder.diverge("split", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("left").writes(a, Access::eColorWrite); })
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("right").writes(b, Access::eColorWrite); });
		builder.pass<NoBody>("converge").reads(a, Access::eSampled).reads(b, Access::eSampled);
		const auto graph = graphOf(decl);
		const auto ordered = order(graph);

		EXPECT_EQ(ordered.size(), 3uz);
		EXPECT_EQ(std::ranges::count(ordered, 2u, &PassHandle::index), 1);
		EXPECT_EQ(ordered.back().index, 2u);
		EXPECT_TRUE(checkZones(graph).empty());
	}

	TEST(Switch, DivergeSharedReadSameLayoutIsValid) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient);
		builder.pass<NoBody>("draw").writes(color, Access::eColorWrite);
		builder.diverge("split", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("left").reads(color, Access::eSampled); })
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("right").reads(color, Access::eSampled); });

		EXPECT_TRUE(checkZones(graphOf(decl)).empty());
	}

	TEST(Switch, DivergeSharedReadDifferentLayoutIsRG0005) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient);
		builder.pass<NoBody>("draw").writes(color, Access::eColorWrite);
		builder.diverge("split", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("left").reads(color, Access::eSampled); })
			.branch(
				1u,
				[&](ref<GroupBuilder> group_) { group_.pass<NoBody>("right").kind(PassKind::eCompute).reads(color, Access::eStorageRead); }
			);

		const auto diags = checkZones(graphOf(decl));
		ASSERT_TRUE(hasCode(diags, "diverge-access-conflict"));
		EXPECT_EQ(engine::diag::formatCode(diags[0].code()->code), "RG0005");
	}

	TEST(Switch, DivergeWriteConflictIsRG0005) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient, Unwritten::eClear);
		builder.diverge("split", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("left").writes(color, Access::eColorWrite); })
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("right").writes(color, Access::eColorWrite); });

		const auto diags = checkZones(graphOf(decl));
		ASSERT_EQ(diags.size(), 1uz);
		EXPECT_EQ(engine::diag::formatCode(diags[0].code()->code), "RG0005");
		EXPECT_NE(diags[0].message().find("left"), String::npos);
		EXPECT_NE(diags[0].message().find("right"), String::npos);
	}

	TEST(Switch, DivergeDisjointMipsDoNotConflict) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(2u), Lifetime::eTransient, Unwritten::eClear);
		builder.diverge("split", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("left").writes(mip(color, 0u), Access::eColorWrite); })
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("right").writes(mip(color, 1u), Access::eColorWrite); });

		EXPECT_TRUE(checkZones(graphOf(decl)).empty());
	}

	TEST(Switch, DivergeReaderBesideNextWriterIsOrdered) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient);
		builder.pass<NoBody>("draw").writes(color, Access::eColorWrite);
		builder.diverge("split", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("left").reads(color, Access::eSampled); })
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("right").writes(color, Access::eColorWrite); });
		const auto graph = graphOf(decl);

		EXPECT_TRUE(hasEdge(graph, 1u, 2u));
		EXPECT_TRUE(checkZones(graph).empty());
	}

	TEST(Switch, ReaderAfterSwitchWithPreSwitchWriterIsValid) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient, Unwritten::eError);
		builder.pass<NoBody>("init").writes(color, Access::eColorWrite);
		builder.switch_("quality", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("low").writes(color, Access::eColorWrite); })
			.branch(1u, [](ref<GroupBuilder>) {});
		builder.pass<NoBody>("resolve").reads(color, Access::eSampled);
		const auto graph = graphOf(decl);

		EXPECT_TRUE(validate(graph).empty());
		EXPECT_TRUE(hasEdge(graph, 0u, 2u));
		EXPECT_TRUE(hasEdge(graph, 1u, 2u));
		const auto ranges = buildSwitchRanges(order(graph), graph);
		ASSERT_EQ(ranges.size(), 1uz);
		EXPECT_TRUE(ranges[0].unwritten[1].empty());
	}

	TEST(Switch, JoinVersionOrdersNextWriter) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient, Unwritten::eClear);
		builder.switch_("quality", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("low").writes(color, Access::eColorWrite); })
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("high").writes(color, Access::eColorWrite); });
		builder.pass<NoBody>("resolve").reads(color, Access::eSampled);
		builder.pass<NoBody>("next").writes(color, Access::eColorWrite);
		const auto graph = graphOf(decl);

		EXPECT_TRUE(hasEdge(graph, 0u, 2u));
		EXPECT_TRUE(hasEdge(graph, 1u, 2u));
		EXPECT_TRUE(hasEdge(graph, 0u, 3u));
		EXPECT_TRUE(hasEdge(graph, 1u, 3u));
		EXPECT_TRUE(hasEdge(graph, 2u, 3u));
		EXPECT_FALSE(hasEdge(graph, 0u, 1u));
	}

	TEST(Switch, UntouchedBranchStillExitsInJoinState) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient, Unwritten::eClear);
		const auto other = builder.resource("other", image(), Lifetime::eTransient, Unwritten::eClear);
		builder.switch_("quality", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("low").writes(color, Access::eColorWrite); })
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("high").writes(other, Access::eColorWrite); });
		builder.pass<NoBody>("resolve").reads(color, Access::eSampled);
		const auto graph = graphOf(decl);
		const auto ranges = buildSwitchRanges(order(graph), graph);

		ASSERT_EQ(ranges.size(), 1uz);
		const auto images = imagesOf(ranges[0].branchExit[1], color);
		ASSERT_EQ(images.size(), 1uz);
		EXPECT_EQ(images[0].oldLayout, vk::ImageLayout::eUndefined);
		EXPECT_EQ(images[0].newLayout, vk::ImageLayout::eShaderReadOnlyOptimal);
		// A transient with no later use needs no exit barrier.
		EXPECT_TRUE(imagesOf(ranges[0].branchExit[0], other).empty());
		EXPECT_TRUE(imagesOf(ranges[0].branchExit[1], other).empty());
	}

	TEST(Switch, LaterSwitchLowestBranchSetsJoinState) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient, Unwritten::eClear);
		builder.switch_("quality", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("low").writes(color, Access::eColorWrite); })
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("high").writes(color, Access::eColorWrite); });
		builder.switch_("post", 2u)
			.branch(
				0u,
				[&](ref<GroupBuilder> group_) {
					group_.pass<NoBody>("storage").kind(PassKind::eCompute).reads(color, Access::eStorageRead);
				}
			)
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("sample").reads(color, Access::eSampled); });
		const auto graph = graphOf(decl);
		const auto ranges = buildSwitchRanges(order(graph), graph);

		ASSERT_EQ(ranges.size(), 2uz);
		for (const auto& exit : ranges[0].branchExit) {
			const auto images = imagesOf(exit, color);
			ASSERT_EQ(images.size(), 1uz);
			EXPECT_EQ(images[0].newLayout, vk::ImageLayout::eGeneral);
			EXPECT_EQ(images[0].dstStage, vk::PipelineStageFlagBits2::eComputeShader);
		}
	}

	TEST(Switch, FirstWriterInEachBranchClears) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(1u, vk::ClearValue {}), Lifetime::eTransient);
		builder.switch_("quality", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("low").writes(color, Access::eColorWrite); })
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("high").writes(color, Access::eColorWrite); });
		builder.pass<NoBody>("resolve").reads(color, Access::eSampled);
		const auto graph = graphOf(decl);
		const auto ordered = order(graph);

		for (u32 position = 0u; position < 2u; ++position) {
			const auto ops = deriveLoadStore(ordered, graph, position, whole(color));
			EXPECT_EQ(ops.load, vk::AttachmentLoadOp::eClear);
			EXPECT_EQ(ops.store, vk::AttachmentStoreOp::eStore);
		}
	}

	TEST(Switch, ExternalInputOfLaterBranchPassIsHoisted) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient, Unwritten::eClear);
		const auto mask = builder.resource("mask", image(), Lifetime::eTransient, Unwritten::eClear);
		auto quality = builder.switch_("quality", 2u);
		quality.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("low").writes(color, Access::eColorWrite); });
		builder.pass<NoBody>("prepare").writes(mask, Access::eColorWrite);
		quality.branch(
			1u,
			[&](ref<GroupBuilder> group_) { group_.pass<NoBody>("high").reads(mask, Access::eSampled).writes(color, Access::eColorWrite); }
		);
		const auto graph = graphOf(decl);

		auto optimised = order(graph);
		optimise(optimised, graph);
		for (const auto& ordered : { order(graph), optimised }) {
			ASSERT_EQ(ordered.size(), 3uz);
			EXPECT_EQ(ordered[0].index, 1u);
			EXPECT_EQ(ordered[1].index, 0u);
			EXPECT_EQ(ordered[2].index, 2u);
		}
	}

	TEST(Switch, ForcedBranchInterleaveIsDiagnosed) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient, Unwritten::eClear);
		const auto mask = builder.resource("mask", image(), Lifetime::eTransient, Unwritten::eClear);
		auto quality = builder.switch_("quality", 2u);
		quality.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("first").writes(color, Access::eColorWrite); });
		builder.pass<NoBody>("bridge").reads(color, Access::eSampled).writes(mask, Access::eColorWrite);
		quality.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("second").reads(mask, Access::eSampled); });

		const auto diags = validate(graphOf(decl));
		const auto found = std::ranges::find_if(
			diags,
			[](const auto& d_) { return d_.code() != nullptr && d_.code()->key == "switch-interleave"; }
		);
		ASSERT_NE(found, diags.end());
		EXPECT_EQ(engine::diag::formatCode(found->code()->code), "RG0012");
		EXPECT_NE(found->message().find("bridge"), String::npos);
		EXPECT_NE(found->message().find("quality"), String::npos);
	}

	TEST(Switch, SecondBranchEntryStartsFromSwitchEntryState) {
		const auto decl = joinedSwitch(
			Lifetime::eTransient,
			Unwritten::eError,
			[](ref<GroupBuilder> group_, ResourceHandle color_) {
				group_.pass<NoBody>("high").kind(PassKind::eCompute).writes(color_, Access::eStorageWrite);
			}
		);
		const auto graph = graphOf(decl);
		const auto ordered = order(graph);
		const auto frame = deriveBarriers(ordered, graph);

		const auto images = imagesOf(frame.beforePass[positionOf(ordered, 1u)], ResourceHandle { 0u });
		ASSERT_EQ(images.size(), 1uz);
		EXPECT_EQ(images[0].oldLayout, vk::ImageLayout::eUndefined);
		EXPECT_EQ(images[0].newLayout, vk::ImageLayout::eGeneral);
	}

	TEST(Switch, PostSwitchBarrierStartsFromJoinState) {
		const auto decl = joinedSwitch(
			Lifetime::eTransient,
			Unwritten::eError,
			[](ref<GroupBuilder> group_, ResourceHandle color_) {
				group_.pass<NoBody>("high").kind(PassKind::eCompute).writes(color_, Access::eStorageWrite);
			}
		);
		const auto graph = graphOf(decl);
		const auto ordered = order(graph);
		const auto frame = deriveBarriers(ordered, graph);

		EXPECT_TRUE(imagesOf(frame.beforePass[positionOf(ordered, 2u)], ResourceHandle { 0u }).empty());
	}

	TEST(Switch, ReadInOneBranchWriteInOtherIsJoined) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient, Unwritten::eError);
		builder.pass<NoBody>("pre").writes(color, Access::eColorWrite);
		builder.switch_("quality", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("sample").reads(color, Access::eSampled); })
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("paint").writes(color, Access::eColorWrite); });
		builder.pass<NoBody>("resolve").kind(PassKind::eCompute).reads(color, Access::eStorageRead);
		const auto graph = graphOf(decl);
		const auto ranges = buildSwitchRanges(order(graph), graph);

		ASSERT_EQ(ranges.size(), 1uz);
		for (const auto& exit : ranges[0].branchExit) {
			const auto images = imagesOf(exit, ResourceHandle { 0u });
			ASSERT_EQ(images.size(), 1uz);
			EXPECT_EQ(images[0].newLayout, vk::ImageLayout::eGeneral);
		}

		EXPECT_EQ(imagesOf(ranges[0].branchExit[0], ResourceHandle { 0u })[0].oldLayout, vk::ImageLayout::eShaderReadOnlyOptimal);
	}

	TEST(Switch, ReadOnlyBranchUseIsJoined) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient, Unwritten::eError);
		builder.pass<NoBody>("pre").writes(color, Access::eColorWrite);
		builder.switch_("quality", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("sample").reads(color, Access::eSampled); })
			.branch(
				1u,
				[&](ref<GroupBuilder> group_) { group_.pass<NoBody>("load").kind(PassKind::eCompute).reads(color, Access::eStorageRead); }
			);
		builder.pass<NoBody>("resolve").reads(color, Access::eSampled);
		const auto graph = graphOf(decl);
		const auto ranges = buildSwitchRanges(order(graph), graph);

		ASSERT_EQ(ranges.size(), 1uz);
		const auto images = imagesOf(ranges[0].branchExit[1], ResourceHandle { 0u });
		ASSERT_EQ(images.size(), 1uz);
		EXPECT_EQ(images[0].oldLayout, vk::ImageLayout::eGeneral);
		EXPECT_EQ(images[0].newLayout, vk::ImageLayout::eShaderReadOnlyOptimal);
		EXPECT_TRUE(imagesOf(ranges[0].branchExit[0], ResourceHandle { 0u }).empty());
	}

	TEST(Switch, JoinIsPerMip) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(2u), Lifetime::eTransient, Unwritten::eClear);
		builder.switch_("quality", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("low").writes(mip(color, 0u), Access::eColorWrite); })
			.branch(1u, [](ref<GroupBuilder>) {});
		builder.pass<NoBody>("resolve").reads(mip(color, 1u), Access::eSampled);
		const auto graph = graphOf(decl);
		const auto ranges = buildSwitchRanges(order(graph), graph);

		ASSERT_EQ(ranges.size(), 1uz);
		for (const auto& exit : ranges[0].branchExit) {
			for (const auto& barrier : imagesOf(exit, ResourceHandle { 0u })) {
				EXPECT_EQ(barrier.view.mips.first, 0u);
				EXPECT_EQ(barrier.view.mips.count, 1u);
			}
		}

		ASSERT_EQ(ranges[0].unwritten[1].size(), 1uz);
		EXPECT_EQ(ranges[0].unwritten[1][0].view.mips.first, 0u);
		EXPECT_EQ(ranges[0].unwritten[1][0].view.mips.count, 1u);
		EXPECT_TRUE(ranges[0].unwritten[1][0].readers.empty());
	}

	TEST(Switch, ReadModifyWriteSiblingStillConflicts) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("pre").writes(color, Access::eColorWrite);
		builder.diverge("split", 2u)
			.branch(
				0u,
				[&](ref<GroupBuilder> group_) {
					group_.pass<NoBody>("left").kind(PassKind::eCompute).reads(color, Access::eStorageRead).writes(
						color,
						Access::eStorageWrite
					);
				}
			)
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("right").writes(color, Access::eColorWrite); });

		EXPECT_TRUE(hasCode(checkZones(graphOf(decl)), "diverge-access-conflict"));
	}

	TEST(Switch, PersistentReadAfterPartialSwitchNeedsKeepLast) {
		const auto partial = joinedSwitch(Lifetime::ePersistent, Unwritten::eError, [](ref<GroupBuilder>, ResourceHandle) {});
		EXPECT_TRUE(hasCode(validate(graphOf(partial)), "read-without-writer"));

		const auto kept = joinedSwitch(Lifetime::ePersistent, Unwritten::eKeepLast, [](ref<GroupBuilder>, ResourceHandle) {});
		EXPECT_FALSE(hasCode(validate(graphOf(kept)), "read-without-writer"));
	}

	TEST(Switch, WriterInEarlierSwitchIsNotPreSwitchVersion) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient, Unwritten::eError);
		builder.switch_("first", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("a").writes(color, Access::eColorWrite); })
			.branch(1u, [](ref<GroupBuilder>) {});
		builder.switch_("second", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("b").writes(color, Access::eColorWrite); })
			.branch(1u, [](ref<GroupBuilder>) {});
		builder.pass<NoBody>("resolve").reads(color, Access::eSampled);

		EXPECT_TRUE(hasCode(validate(graphOf(decl)), "read-without-writer"));
	}

	TEST(Switch, NestedSwitchJoinsInnerThenOuter) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient, Unwritten::eError);
		builder.switch_("outer", 2u)
			.branch(
				0u,
				[&](ref<GroupBuilder> group_) {
					group_.switch_("inner", 2u)
						.branch(0u, [&](ref<GroupBuilder> inner_) { inner_.pass<NoBody>("raster").writes(color, Access::eColorWrite); })
						.branch(
							1u,
							[&](ref<GroupBuilder> inner_) {
								inner_.pass<NoBody>("compute").kind(PassKind::eCompute).writes(color, Access::eStorageWrite);
							}
						);
				}
			)
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("plain").writes(color, Access::eColorWrite); });
		builder.pass<NoBody>("resolve").reads(color, Access::eSampled);
		const auto graph = graphOf(decl);
		const auto ranges = buildSwitchRanges(order(graph), graph);

		ASSERT_EQ(ranges.size(), 2uz);
		for (const auto& range : ranges) {
			const auto& name = decl.branchings[range.switchIndex].name;
			for (u32 branch = 0u; branch < 2u; ++branch) {
				const auto images = imagesOf(range.branchExit[branch], ResourceHandle { 0u });
				if (name == "outer" && branch == 0u) {
					// The inner switch already joined to the outer join state.
					EXPECT_TRUE(images.empty());
					continue;
				}

				ASSERT_EQ(images.size(), 1uz);
				EXPECT_EQ(images[0].newLayout, vk::ImageLayout::eShaderReadOnlyOptimal);
			}
		}
	}

	TEST(Switch, EmptyBranchStillGetsExitBarrier) {
		const auto decl = joinedSwitch(Lifetime::eTransient, Unwritten::eClear, [](ref<GroupBuilder>, ResourceHandle) {});
		const auto graph = graphOf(decl);
		const auto ranges = buildSwitchRanges(order(graph), graph);

		ASSERT_EQ(ranges.size(), 1uz);
		const auto images = imagesOf(ranges[0].branchExit[1], ResourceHandle { 0u });
		ASSERT_EQ(images.size(), 1uz);
		EXPECT_EQ(images[0].oldLayout, vk::ImageLayout::eUndefined);
		EXPECT_EQ(images[0].newLayout, vk::ImageLayout::eShaderReadOnlyOptimal);
	}

	TEST(Switch, MutuallyBlockingSwitchesAreDiagnosed) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto r = builder.resource("r", image(), Lifetime::eTransient, Unwritten::eClear);
		const auto s = builder.resource("s", image(), Lifetime::eTransient, Unwritten::eClear);
		auto alpha = builder.switch_("alpha", 2u);
		auto beta = builder.switch_("beta", 2u);
		alpha.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("a1").writes(r, Access::eColorWrite); });
		beta.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("b1").reads(r, Access::eSampled); });
		beta.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("b2").writes(s, Access::eColorWrite); });
		alpha.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("a2").reads(s, Access::eSampled); });

		EXPECT_TRUE(hasSwitchCycle(decl));
	}

	TEST(Switch, SwitchCycleThroughOutsidePassesIsDiagnosed) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto r = builder.resource("r", image(), Lifetime::eTransient, Unwritten::eClear);
		const auto t = builder.resource("t", image(), Lifetime::eTransient, Unwritten::eClear);
		const auto s = builder.resource("s", image(), Lifetime::eTransient, Unwritten::eClear);
		const auto u = builder.resource("u", image(), Lifetime::eTransient, Unwritten::eClear);
		auto alpha = builder.switch_("alpha", 2u);
		auto beta = builder.switch_("beta", 2u);
		alpha.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("a1").writes(r, Access::eColorWrite); });
		builder.pass<NoBody>("x").reads(r, Access::eSampled).writes(t, Access::eColorWrite);
		beta.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("b1").reads(t, Access::eSampled); });
		beta.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("b2").writes(s, Access::eColorWrite); });
		builder.pass<NoBody>("y").reads(s, Access::eSampled).writes(u, Access::eColorWrite);
		alpha.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("a2").reads(u, Access::eSampled); });

		EXPECT_TRUE(hasSwitchCycle(decl));
	}

	TEST(Switch, IndependentSwitchesAreNotACycle) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto r = builder.resource("r", image(), Lifetime::eTransient, Unwritten::eClear);
		builder.switch_("alpha", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("a1").writes(r, Access::eColorWrite); })
			.branch(1u, [](ref<GroupBuilder>) {});
		builder.switch_("beta", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("b1").reads(r, Access::eSampled); })
			.branch(1u, [](ref<GroupBuilder>) {});

		EXPECT_FALSE(hasSwitchCycle(decl));
	}

	TEST(Switch, JoinIsPerLayer) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", layered(2u), Lifetime::eTransient, Unwritten::eClear);
		builder.switch_("quality", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("low").writes(layer(color, 0u), Access::eColorWrite); })
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("high").writes(layer(color, 1u), Access::eColorWrite); });
		builder.pass<NoBody>("resolve").reads(color, Access::eSampled);
		const auto graph = graphOf(decl);
		const auto ranges = buildSwitchRanges(order(graph), graph);

		ASSERT_EQ(ranges.size(), 1uz);
		for (u32 branch = 0u; branch < 2u; ++branch) {
			ASSERT_EQ(ranges[0].unwritten[branch].size(), 1uz);
			EXPECT_EQ(ranges[0].unwritten[branch][0].view.layers.first, 1u - branch);
			EXPECT_EQ(ranges[0].unwritten[branch][0].view.layers.count, 1u);
		}
	}

	TEST(Switch, PreSwitchPartialLayerWriteNeedsUnwritten) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", layered(2u), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("pre").writes(layer(color, 0u), Access::eColorWrite);
		builder.switch_("quality", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("low").writes(color, Access::eColorWrite); })
			.branch(1u, [](ref<GroupBuilder>) {});
		builder.pass<NoBody>("resolve").reads(color, Access::eSampled);
		const auto graph = graphOf(decl);
		const auto ranges = buildSwitchRanges(order(graph), graph);

		ASSERT_EQ(ranges.size(), 1uz);
		ASSERT_EQ(ranges[0].unwritten[1].size(), 1uz);
		EXPECT_EQ(ranges[0].unwritten[1][0].view.layers.first, 1u);
		EXPECT_EQ(ranges[0].unwritten[1][0].view.layers.count, 1u);
	}

	TEST(Switch, NestedSiblingSwitchCycleIsDiagnosed) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto r = builder.resource("r", image(), Lifetime::eTransient, Unwritten::eClear);
		const auto s = builder.resource("s", image(), Lifetime::eTransient, Unwritten::eClear);
		builder.switch_("outer", 2u)
			.branch(
				0u,
				[&](ref<GroupBuilder> group_) {
					auto alpha = group_.switch_("alpha", 2u);
					auto beta = group_.switch_("beta", 2u);
					alpha.branch(0u, [&](ref<GroupBuilder> inner_) { inner_.pass<NoBody>("a1").writes(r, Access::eColorWrite); });
					beta.branch(0u, [&](ref<GroupBuilder> inner_) { inner_.pass<NoBody>("b1").reads(r, Access::eSampled); });
					beta.branch(1u, [&](ref<GroupBuilder> inner_) { inner_.pass<NoBody>("b2").writes(s, Access::eColorWrite); });
					alpha.branch(1u, [&](ref<GroupBuilder> inner_) { inner_.pass<NoBody>("a2").reads(s, Access::eSampled); });
				}
			)
			.branch(1u, [](ref<GroupBuilder>) {});

		EXPECT_TRUE(hasSwitchCycle(decl));
		// The split switch still yields one range each; the later fragment steps as plain passes.
		const auto graph = graphOf(decl);
		const auto ranges = buildSwitchRanges(order(graph), graph);
		for (u32 sw = 0u; sw < decl.branchings.size(); ++sw) {
			EXPECT_LE(std::ranges::count(ranges, sw, [](const auto& range_) { return range_.switchIndex; }), 1);
		}
	}

	TEST(Switch, NestedSwitchNamesItsParent) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient, Unwritten::eClear);
		builder.switch_("outer", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("plain").writes(color, Access::eColorWrite); })
			.branch(
				1u,
				[&](ref<GroupBuilder> group_) {
					group_.switch_("inner", 2u)
						.branch(0u, [&](ref<GroupBuilder> inner_) { inner_.pass<NoBody>("i0").writes(color, Access::eColorWrite); })
						.branch(1u, [&](ref<GroupBuilder> inner_) { inner_.pass<NoBody>("i1").writes(color, Access::eColorWrite); });
				}
			);
		const auto graph = graphOf(decl);
		const auto ranges = buildSwitchRanges(order(graph), graph);

		ASSERT_EQ(ranges.size(), 2uz);
		EXPECT_FALSE(ranges[0].parentTable.has_value());
		EXPECT_FALSE(ranges[0].parentBranch.has_value());
		ASSERT_TRUE(ranges[1].parentTable.has_value());
		ASSERT_TRUE(ranges[1].parentBranch.has_value());
		EXPECT_EQ(*ranges[1].parentTable, 0u);
		EXPECT_EQ(*ranges[1].parentBranch, 1u);
	}

	TEST(Switch, HistoryVersionZeroReadJoins) {
		constexpr RestingState sampledRest { .layout = vk::ImageLayout::eShaderReadOnlyOptimal, .access = Access::eSampled };
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto hzb = builder.resource("hzb", image(), Lifetime::eHistory, Unwritten::eKeepLast, sampledRest);
		builder.switch_("quality", 2u)
			.branch(
				0u,
				[&](ref<GroupBuilder> group_) { group_.pass<NoBody>("load").kind(PassKind::eCompute).reads(hzb, Access::eStorageRead); }
			)
			.branch(1u, [](ref<GroupBuilder>) {});
		const auto graph = graphOf(decl);
		const auto ranges = buildSwitchRanges(order(graph), graph);

		ASSERT_EQ(ranges.size(), 1uz);
		// The v0 read is tracked on the history-prev pseudo resource, which the branch joins to its resting state.
		ASSERT_FALSE(ranges[0].branchExit[0].images.empty());
		EXPECT_EQ(ranges[0].branchExit[0].images[0].view.handle.index, static_cast<u32>(decl.resources.size()) + hzb.index);
		EXPECT_EQ(ranges[0].branchExit[0].images[0].newLayout, vk::ImageLayout::eShaderReadOnlyOptimal);
		EXPECT_TRUE(ranges[0].branchExit[1].images.empty());
	}

	TEST(Switch, LaterSwitchWriteBeatsReadInJoinState) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient, Unwritten::eClear);
		builder.switch_("quality", 2u)
			.branch(
				0u,
				[&](ref<GroupBuilder> group_) { group_.pass<NoBody>("low").kind(PassKind::eCompute).writes(color, Access::eStorageWrite); }
			)
			.branch(
				1u,
				[&](ref<GroupBuilder> group_) { group_.pass<NoBody>("high").kind(PassKind::eCompute).writes(color, Access::eStorageWrite); }
			);
		builder.switch_("post", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("sample").reads(color, Access::eSampled); })
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("draw").writes(color, Access::eColorWrite); });
		const auto graph = graphOf(decl);
		const auto ranges = buildSwitchRanges(order(graph), graph);

		ASSERT_EQ(ranges.size(), 2uz);
		for (const auto& exit : ranges[0].branchExit) {
			const auto images = imagesOf(exit, color);
			ASSERT_EQ(images.size(), 1uz);
			EXPECT_EQ(images[0].newLayout, vk::ImageLayout::eColorAttachmentOptimal);
		}
	}

	TEST(Switch, SecondTopLevelSwitchNestsUnderItsOwnSlot) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient, Unwritten::eClear);
		builder.switch_("first", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("f0").writes(color, Access::eColorWrite); })
			.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("f1").writes(color, Access::eColorWrite); });
		builder.switch_("second", 2u)
			.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("s0").writes(color, Access::eColorWrite); })
			.branch(
				1u,
				[&](ref<GroupBuilder> group_) {
					group_.switch_("nested", 2u)
						.branch(0u, [&](ref<GroupBuilder> inner_) { inner_.pass<NoBody>("n0").writes(color, Access::eColorWrite); })
						.branch(1u, [&](ref<GroupBuilder> inner_) { inner_.pass<NoBody>("n1").writes(color, Access::eColorWrite); });
				}
			);
		const auto graph = graphOf(decl);
		const auto ranges = buildSwitchRanges(order(graph), graph);

		ASSERT_EQ(ranges.size(), 3uz);
		EXPECT_FALSE(ranges[0].parentTable.has_value());
		EXPECT_FALSE(ranges[1].parentTable.has_value());
		ASSERT_TRUE(ranges[2].parentTable.has_value());
		EXPECT_EQ(*ranges[2].parentTable, 1u);
		EXPECT_EQ(*ranges[2].parentBranch, 1u);
	}

	TEST(Switch, SwitchUnderDivergeHasNoParent) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto color = builder.resource("color", image(), Lifetime::eTransient, Unwritten::eClear);
		builder.diverge("zone", 2u)
			.branch(
				0u,
				[&](ref<GroupBuilder> group_) {
					group_.switch_("nested", 2u)
						.branch(0u, [&](ref<GroupBuilder> inner_) { inner_.pass<NoBody>("n0").writes(color, Access::eColorWrite); })
						.branch(1u, [&](ref<GroupBuilder> inner_) { inner_.pass<NoBody>("n1").writes(color, Access::eColorWrite); });
				}
			)
			.branch(1u, [](ref<GroupBuilder>) {});
		const auto graph = graphOf(decl);
		const auto ranges = buildSwitchRanges(order(graph), graph);

		ASSERT_EQ(ranges.size(), 1uz);
		EXPECT_FALSE(ranges[0].parentTable.has_value());
		EXPECT_FALSE(ranges[0].parentBranch.has_value());
	}

	TEST(Switch, MergeAcrossBranchesOfBlocks) {
		class FnBlock final :
			public EffectBlock {
		public:
			FnBlock(StringView name_, std::function<void(ref<BlockBuilder>)> declare_) :
				_name(name_),
				_declare(std::move(declare_)) {}

		private:
			StringView _name;
			std::function<void(ref<BlockBuilder>)> _declare;

		public:
			[[nodiscard]] StringView name() const noexcept override {
				return _name;
			}

			void declare(ref<BlockBuilder> builder_) const override {
				_declare(builder_);
			}
		};

		auto registry = BlockRegistry {};
		ASSERT_TRUE(
			registry.add(make_uptr<FnBlock>("a", [](ref<BlockBuilder> builder_) {
				builder_.provides(feature("a"));
				const auto color = builder_.resource("c", image(), Lifetime::eTransient, Unwritten::eClear);
				builder_.pass<NoBody>("wa").in(slot("depth")).writes(color, Access::eColorWrite);
			})).has_value()
		);
		ASSERT_TRUE(
			registry.add(make_uptr<FnBlock>("b", [](ref<BlockBuilder> builder_) {
				builder_.provides(feature("b"));
				const auto color = builder_.resource("c", image(), Lifetime::eTransient, Unwritten::eClear);
				builder_.switch_("quality", 2u)
				.branch(0u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("low").in(slot("lighting")).writes(color, Access::
					eColorWrite); })
				.branch(1u, [&](ref<GroupBuilder> group_) { group_.pass<NoBody>("high").in(slot("lighting")).writes(color, Access::
					eColorWrite); });
			})).has_value()
		);
		ASSERT_TRUE(
			registry.add(make_uptr<FnBlock>("c", [](ref<BlockBuilder> builder_) {
				builder_.provides(feature("c"));
				const auto color = builder_.resource("c", image(), Lifetime::eTransient, Unwritten::eClear);
				builder_.pass<NoBody>("read").in(slot("post")).reads(color, Access::eSampled);
			})).has_value()
		);
		const auto shape = Shape { "forward", { slot("depth"), slot("lighting"), slot("post") } };

		const auto graph = expand(shape, registry, FeatureSet { feature("a"), feature("b"), feature("c") });

		ASSERT_TRUE(graph.has_value());
		ASSERT_EQ(graph->declaration.resources.size(), 1uLL);
		ASSERT_EQ(graph->declaration.passes.size(), 4uLL);
		const auto indexOfPass = [&](StringView name_) {
			return static_cast<u32>(std::ranges::find(graph->declaration.passes, name_, &DeclaredPass::name) - graph->declaration.passes.
				begin());
		};
		const auto reader = indexOfPass("read");
		for (const auto name : { "wa", "low", "high" }) {
			EXPECT_TRUE(hasEdge(*graph, indexOfPass(name), reader)) << name;
		}

		EXPECT_TRUE(validate(*graph).empty());
	}
}
