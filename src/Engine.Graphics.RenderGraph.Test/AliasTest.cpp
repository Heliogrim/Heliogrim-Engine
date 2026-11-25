#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;

using namespace hg;
using namespace hg::engine::render::graph;

namespace RenderGraph {
	namespace {
		struct NoBody {};

		ImageDesc image(vk::Format format_, ExtentRule extent_) {
			return ImageDesc {
				.format = format_, .extent = extent_, .layers = 1, .mips = 1, .samples = vk::SampleCountFlagBits::e1, .clear = None
			};
		}

		ImageDesc relative(vk::Format format_ = vk::Format::eR16G16B16A16Sfloat) {
			return image(
				format_,
				ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = math::uivec3 { 0, 0, 0 }, .scale = 1.F }
			);
		}

		ImageDesc fixed(vk::Format format_, u32 edge_) {
			return image(format_, ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { edge_, edge_, 1 }, .scale = 1.F });
		}

		/** Bytes per texel times texel count, aligned to 64 KiB; one memory type, so the device stays out of the test. */
		class FakeSizes final :
			public SizeQuery {
		public:
			MemoryRequirement of(ref<const ResourceDesc> desc_, ref<const TargetExtent> target_) override {
				const auto& desc = std::get<ImageDesc>(desc_);
				const auto extent = resolve(desc.extent, target_);
				auto texel = u64 { 4uLL };
				if (desc.format == vk::Format::eR16G16B16A16Sfloat) {
					texel = 8u;
				}

				return MemoryRequirement { .size = texel * extent.x * extent.y * extent.z, .alignment = 65536u, .memoryTypeBits = 1u };
			}
		};

		/** Answers per format from a table, so a test can pick size, alignment and memory types directly. */
		class TableSizes final :
			public SizeQuery {
		public:
			explicit TableSizes(DenseMap<vk::Format, MemoryRequirement> table_) :
				table(std::move(table_)) {}

			MemoryRequirement of(ref<const ResourceDesc> desc_, ref<const TargetExtent>) override {
				return table.at(std::get<ImageDesc>(desc_).format);
			}

		private:
			DenseMap<vk::Format, MemoryRequirement> table;
		};

		constexpr TargetExtent target { math::uivec3 { 1920, 1080, 1 } };

		ExpandedGraph graphOf(ref<const Declaration> decl_) {
			auto graph = ExpandedGraph {};
			graph.declaration = decl_;
			graph.live.assign(decl_.passes.size(), true);
			return graph;
		}

		/** Same block and intersecting byte ranges. */
		bool shares(ref<const AliasPlan> plan_, ResourceHandle left_, ResourceHandle right_) {
			const auto& left = plan_.placement.at(left_);
			const auto& right = plan_.placement.at(right_);
			return left.block == right.block && left.offset < right.offset + right.size && right.offset < left.offset + left.size;
		}

		bool intersect(ref<const Interval> left_, ref<const Interval> right_) {
			return left_.first <= right_.last && right_.first <= left_.last;
		}
	}

	TEST(Alias, LifetimesSpanFirstToLastUseOfTransientsOnly) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto a = builder.resource("a", relative(), Lifetime::eTransient, Unwritten::eClear);
		const auto b = builder.resource("b", relative(), Lifetime::eTransient, Unwritten::eClear);
		const auto kept = builder.resource("kept", relative(), Lifetime::ePersistent, Unwritten::eClear);
		builder.pass<NoBody>("p0").writes(a, Access::eColorWrite);
		builder.pass<NoBody>("p1").reads(a, Access::eSampled).writes(b, Access::eColorWrite);
		builder.pass<NoBody>("p2").reads(b, Access::eSampled).writes(kept, Access::eColorWrite);
		const auto graph = graphOf(decl);

		const auto spans = lifetimes(order(graph), graph);

		EXPECT_EQ(spans.size(), 2uLL);
		EXPECT_EQ(spans.at(a).first, 0u);
		EXPECT_EQ(spans.at(a).last, 1u);
		EXPECT_EQ(spans.at(b).first, 1u);
		EXPECT_EQ(spans.at(b).last, 2u);
		EXPECT_FALSE(spans.contains(kept));
	}

	TEST(Alias, DisjointLifetimesShareMemory) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto a = builder.resource("a", relative(), Lifetime::eTransient, Unwritten::eClear);
		const auto b = builder.resource("b", relative(), Lifetime::eTransient, Unwritten::eClear);
		const auto c = builder.resource("c", relative(), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("p0").writes(a, Access::eColorWrite);
		builder.pass<NoBody>("p1").reads(a, Access::eSampled).writes(b, Access::eColorWrite);
		builder.pass<NoBody>("p2").reads(b, Access::eSampled).writes(c, Access::eColorWrite);
		const auto graph = graphOf(decl);

		const auto spans = lifetimes(order(graph), graph);
		auto sizes = FakeSizes {};
		const auto plan = planAliases(graph, spans, sizes, target);

		ASSERT_FALSE(intersect(spans.at(a), spans.at(c)));
		EXPECT_TRUE(shares(plan, a, c));
		EXPECT_FALSE(shares(plan, a, b));
		EXPECT_FALSE(shares(plan, b, c));
		EXPECT_EQ(plan.blocks.size(), 2uz);
	}

	TEST(Alias, OverlappingLifetimesDoNotShare) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto a = builder.resource("a", relative(), Lifetime::eTransient, Unwritten::eClear);
		const auto b = builder.resource("b", relative(), Lifetime::eTransient, Unwritten::eClear);
		const auto c = builder.resource("c", relative(), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("p0").writes(a, Access::eColorWrite);
		builder.pass<NoBody>("p1").writes(b, Access::eColorWrite);
		builder.pass<NoBody>("p2").reads(a, Access::eSampled).reads(b, Access::eSampled).writes(c, Access::eColorWrite);
		const auto graph = graphOf(decl);

		const auto spans = lifetimes(order(graph), graph);
		auto sizes = FakeSizes {};
		const auto plan = planAliases(graph, spans, sizes, target);

		EXPECT_FALSE(shares(plan, a, b));
		EXPECT_FALSE(shares(plan, a, c));
		EXPECT_FALSE(shares(plan, b, c));
	}

	TEST(Alias, PersistentNeverAliases) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto lut = builder.resource("lut", fixed(vk::Format::eR16G16Sfloat, 512u), Lifetime::ePersistent, Unwritten::eClear);
		const auto t = builder.resource("t", fixed(vk::Format::eR16G16Sfloat, 512u), Lifetime::eTransient, Unwritten::eClear);
		const auto out = builder.resource("out", relative(), Lifetime::eImported, Unwritten::eClear);
		builder.pass<NoBody>("bake").writes(lut, Access::eColorWrite);
		builder.pass<NoBody>("use").reads(lut, Access::eSampled).writes(out, Access::eColorWrite);
		builder.pass<NoBody>("t0").writes(t, Access::eColorWrite);
		builder.pass<NoBody>("t1").reads(t, Access::eSampled).writes(out, Access::eColorWrite);
		const auto graph = graphOf(decl);

		const auto spans = lifetimes(order(graph), graph);
		auto sizes = FakeSizes {};
		const auto plan = planAliases(graph, spans, sizes, target);

		EXPECT_FALSE(spans.contains(lut));
		EXPECT_FALSE(spans.contains(out));
		EXPECT_FALSE(plan.placement.contains(lut));
		EXPECT_FALSE(plan.placement.contains(out));
		EXPECT_TRUE(plan.placement.contains(t));
	}

	TEST(Alias, SwitchBranchesShareMemory) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto a = builder.resource("a", relative(), Lifetime::eTransient, Unwritten::eClear);
		const auto b = builder.resource("b", relative(), Lifetime::eTransient, Unwritten::eClear);
		builder.switch_("quality", 2u)
			.branch(
				0u,
				[&](ref<GroupBuilder> group_) {
					group_.pass<NoBody>("lowWrite").writes(a, Access::eColorWrite);
					group_.pass<NoBody>("lowRead").reads(a, Access::eSampled);
				}
			)
			.branch(
				1u,
				[&](ref<GroupBuilder> group_) {
					group_.pass<NoBody>("highWrite").writes(b, Access::eColorWrite);
					group_.pass<NoBody>("highRead").reads(b, Access::eSampled);
				}
			);
		const auto graph = graphOf(decl);

		// interleaved, so the intervals intersect and only the switch keeps them apart
		const auto spans = lifetimes(Vector<PassHandle> { { 0u }, { 2u }, { 1u }, { 3u } }, graph);
		auto sizes = FakeSizes {};
		const auto plan = planAliases(graph, spans, sizes, target);

		ASSERT_TRUE(intersect(spans.at(a), spans.at(b)));
		EXPECT_TRUE(shares(plan, a, b));
		EXPECT_EQ(plan.blocks.size(), 1uz);
	}

	TEST(Alias, DivergeBranchesNeverShareMemory) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto a = builder.resource("a", relative(), Lifetime::eTransient, Unwritten::eClear);
		const auto b = builder.resource("b", relative(), Lifetime::eTransient, Unwritten::eClear);
		builder.diverge("split", 2u)
			.branch(
				0u,
				[&](ref<GroupBuilder> group_) {
					group_.pass<NoBody>("leftWrite").writes(a, Access::eColorWrite);
					group_.pass<NoBody>("leftRead").reads(a, Access::eSampled);
				}
			)
			.branch(
				1u,
				[&](ref<GroupBuilder> group_) {
					group_.pass<NoBody>("rightWrite").writes(b, Access::eColorWrite);
					group_.pass<NoBody>("rightRead").reads(b, Access::eSampled);
				}
			);
		const auto graph = graphOf(decl);

		// disjoint in this order, but diverge branches run unordered
		const auto spans = lifetimes(Vector<PassHandle> { { 0u }, { 1u }, { 2u }, { 3u } }, graph);
		auto sizes = FakeSizes {};
		const auto plan = planAliases(graph, spans, sizes, target);

		ASSERT_FALSE(intersect(spans.at(a), spans.at(b)));
		EXPECT_FALSE(shares(plan, a, b));
	}

	TEST(Alias, PeakIsBelowDedicatedSum) {
		// The transients of `__Test__Renderer`: depth, shadow map, material outputs, lit colour, post, end pass.
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto lut = builder.resource("brdfLut", fixed(vk::Format::eR16G16Sfloat, 512u), Lifetime::ePersistent, Unwritten::eClear);
		const auto prefilter = builder.resource(
			"prefilter",
			fixed(vk::Format::eR16G16B16A16Sfloat, 1024u),
			Lifetime::ePersistent,
			Unwritten::eClear
		);
		const auto irradiance = builder.resource(
			"irradiance",
			fixed(vk::Format::eR16G16B16A16Sfloat, 64u),
			Lifetime::ePersistent,
			Unwritten::eClear
		);
		const auto shadow = builder.resource("shadowMap", fixed(vk::Format::eD32Sfloat, 2048u), Lifetime::eTransient, Unwritten::eClear);
		const auto depth = builder.resource("depth", relative(vk::Format::eD32Sfloat), Lifetime::eTransient, Unwritten::eClear);
		const auto albedo = builder.resource("albedo", relative(vk::Format::eR8G8B8A8Unorm), Lifetime::eTransient, Unwritten::eClear);
		const auto normal = builder.resource("normal", relative(), Lifetime::eTransient, Unwritten::eClear);
		const auto lit = builder.resource("sceneColor", relative(), Lifetime::eTransient, Unwritten::eClear);
		const auto post = builder.resource("postColor", relative(vk::Format::eR8G8B8A8Unorm), Lifetime::eTransient, Unwritten::eClear);
		const auto swapchain = builder.resource("swapchain", relative(vk::Format::eR8G8B8A8Unorm), Lifetime::eImported, Unwritten::eClear);

		builder.pass<NoBody>("ibl").writes(lut, Access::eColorWrite).pass().writes(prefilter, Access::eColorWrite).pass().writes(
			irradiance,
			Access::eColorWrite
		);
		builder.pass<NoBody>("dirShadow").writes(shadow, Access::eDepthWrite);
		builder.pass<NoBody>("depthPre").writes(depth, Access::eDepthWrite);
		builder.pass<NoBody>("material").reads(depth, Access::eDepthRead).writes(albedo, Access::eColorWrite).pass().writes(
			normal,
			Access::eColorWrite
		);
		builder.pass<NoBody>("lighting")
			.reads(albedo, Access::eSampled).reads(normal, Access::eSampled).reads(depth, Access::eSampled).reads(shadow, Access::eSampled)
			.reads(lut, Access::eSampled).reads(prefilter, Access::eSampled).reads(irradiance, Access::eSampled)
			.writes(lit, Access::eColorWrite);
		builder.pass<NoBody>("post").reads(lit, Access::eSampled).writes(post, Access::eColorWrite);
		builder.pass<NoBody>("end").reads(post, Access::eSampled).writes(swapchain, Access::eColorWrite);
		const auto graph = graphOf(decl);

		const auto spans = lifetimes(order(graph), graph);
		auto sizes = FakeSizes {};
		const auto plan = planAliases(graph, spans, sizes, target);

		for (const auto persistent : { lut, prefilter, irradiance, swapchain }) {
			EXPECT_FALSE(plan.placement.contains(persistent));
		}

		auto dedicated = u64 { 0uLL };
		for (const auto transient : { shadow, depth, albedo, normal, lit, post }) {
			dedicated += sizes.of(decl.resources[transient.index].desc, target).size;
		}

		auto peak = u64 { 0uLL };
		for (const auto& block : plan.blocks) {
			peak += block.size;
		}

		EXPECT_LT(peak, dedicated);
		EXPECT_TRUE(shares(plan, post, normal) || shares(plan, post, shadow) || shares(plan, post, albedo));
	}

	TEST(Alias, BlockAlignmentIsMaxOfResidents) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto c = builder.resource("c", fixed(vk::Format::eR8Unorm, 1u), Lifetime::eTransient, Unwritten::eClear);
		const auto a = builder.resource("a", fixed(vk::Format::eR8G8Unorm, 1u), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("p0").writes(c, Access::eColorWrite);
		builder.pass<NoBody>("p1").writes(a, Access::eColorWrite);
		const auto graph = graphOf(decl);

		const auto spans = lifetimes(order(graph), graph);
		auto sizes = TableSizes {
			{
				{ vk::Format::eR8Unorm, MemoryRequirement { .size = 4096u, .alignment = 256u, .memoryTypeBits = 1u } },
				{ vk::Format::eR8G8Unorm, MemoryRequirement { .size = 1000u, .alignment = 4096u, .memoryTypeBits = 1u } }
			}
		};
		const auto plan = planAliases(graph, spans, sizes, target);

		ASSERT_EQ(plan.blocks.size(), 1uz);
		EXPECT_TRUE(shares(plan, a, c));
		EXPECT_EQ(plan.blocks[0].alignment, 4096u);
	}

	TEST(Alias, OffsetInsideBlockIsAligned) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto c = builder.resource("c", fixed(vk::Format::eR8Unorm, 1u), Lifetime::eTransient, Unwritten::eClear);
		const auto a = builder.resource("a", fixed(vk::Format::eR8G8Unorm, 1u), Lifetime::eTransient, Unwritten::eClear);
		const auto b = builder.resource("b", fixed(vk::Format::eR16Sfloat, 1u), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("p0").writes(c, Access::eColorWrite);
		builder.pass<NoBody>("p1").writes(a, Access::eColorWrite);
		builder.pass<NoBody>("p2").reads(a, Access::eSampled).writes(b, Access::eColorWrite);
		const auto graph = graphOf(decl);

		const auto spans = lifetimes(order(graph), graph);
		auto sizes = TableSizes {
			{
				{ vk::Format::eR8Unorm, MemoryRequirement { .size = 4096u, .alignment = 4096u, .memoryTypeBits = 1u } },
				{ vk::Format::eR8G8Unorm, MemoryRequirement { .size = 1000u, .alignment = 256u, .memoryTypeBits = 1u } },
				{ vk::Format::eR16Sfloat, MemoryRequirement { .size = 1000u, .alignment = 512u, .memoryTypeBits = 1u } }
			}
		};
		const auto plan = planAliases(graph, spans, sizes, target);

		ASSERT_EQ(plan.blocks.size(), 1uz);
		EXPECT_FALSE(shares(plan, a, b));
		const auto& placed = plan.placement.at(b);
		EXPECT_EQ(placed.block, plan.placement.at(a).block);
		EXPECT_EQ(placed.offset, 1024u);
		EXPECT_EQ(placed.offset % 512u, 0u);
	}

	TEST(Alias, IncompatibleMemoryTypesUseSeparateBlocks) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto a = builder.resource("a", fixed(vk::Format::eR8Unorm, 1u), Lifetime::eTransient, Unwritten::eClear);
		const auto b = builder.resource("b", fixed(vk::Format::eR8G8Unorm, 1u), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("p0").writes(a, Access::eColorWrite);
		builder.pass<NoBody>("p1").writes(b, Access::eColorWrite);
		const auto graph = graphOf(decl);

		const auto spans = lifetimes(order(graph), graph);
		auto sizes = TableSizes {
			{
				{ vk::Format::eR8Unorm, MemoryRequirement { .size = 4096u, .alignment = 256u, .memoryTypeBits = 1u } },
				{ vk::Format::eR8G8Unorm, MemoryRequirement { .size = 4096u, .alignment = 256u, .memoryTypeBits = 2u } }
			}
		};
		const auto plan = planAliases(graph, spans, sizes, target);

		ASSERT_FALSE(intersect(spans.at(a), spans.at(b)));
		EXPECT_EQ(plan.blocks.size(), 2uz);
		EXPECT_NE(plan.placement.at(a).block, plan.placement.at(b).block);
	}

	TEST(Alias, ResourceAroundSwitchDoesNotShareWithBranchResource) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto r = builder.resource("r", relative(), Lifetime::eTransient, Unwritten::eClear);
		const auto s = builder.resource("s", relative(), Lifetime::eTransient, Unwritten::eClear);
		builder.pass<NoBody>("writeR").writes(r, Access::eColorWrite);
		builder.switch_("quality", 2u)
			.branch(
				0u,
				[&](ref<GroupBuilder> group_) {
					group_.pass<NoBody>("lowWrite").writes(s, Access::eColorWrite);
					group_.pass<NoBody>("lowRead").reads(s, Access::eSampled);
				}
			)
			.branch(
				1u,
				[&](ref<GroupBuilder> group_) {
					group_.pass<NoBody>("highRead").reads(r, Access::eSampled);
				}
			);
		builder.pass<NoBody>("readR").reads(r, Access::eSampled);
		const auto graph = graphOf(decl);

		// r lives across the switch; one of its passes sits in the other branch, the rest outside
		const auto spans = lifetimes(Vector<PassHandle> { { 0u }, { 1u }, { 2u }, { 3u }, { 4u } }, graph);
		auto sizes = FakeSizes {};
		const auto plan = planAliases(graph, spans, sizes, target);

		ASSERT_TRUE(intersect(spans.at(r), spans.at(s)));
		EXPECT_FALSE(shares(plan, r, s));
	}
}
