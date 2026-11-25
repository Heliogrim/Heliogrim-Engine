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

		ImageDesc image(vk::Format format_, u32 mips_ = 1u, u32 layers_ = 1u) {
			return ImageDesc {
				.format = format_,
				.extent = ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = math::uivec3 { 0, 0, 0 }, .scale = 1.F },
				.layers = layers_,
				.mips = mips_,
				.samples = vk::SampleCountFlagBits::e1,
				.clear = None
			};
		}

		BufferDesc buffer() {
			return BufferDesc {
				SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = 256, .stride = 0, .countName = "", .capacity = 0, .growth = 1.F }
			};
		}

		ResourceView view(
			ResourceHandle handle_,
			Range mips_,
			Range layers_,
			vk::ImageAspectFlags aspect_ = vk::ImageAspectFlagBits::eColor
		) {
			return ResourceView { .handle = handle_, .mips = mips_, .layers = layers_, .aspect = aspect_ };
		}

		ResourceView mip(ResourceHandle handle_, u32 mip_) {
			return view(handle_, Range { mip_, 1u }, Range { 0u, 1u });
		}

		ResourceView layer(ResourceHandle handle_, u32 layer_, vk::ImageAspectFlags aspect_ = vk::ImageAspectFlagBits::eColor) {
			return view(handle_, Range { 0u, 1u }, Range { layer_, 1u }, aspect_);
		}

		ExpandedGraph graphOf(ref<const Declaration> decl_) {
			auto graph = ExpandedGraph {};
			graph.declaration = decl_;
			graph.live.assign(decl_.passes.size(), true);
			return graph;
		}

		Vector<ImageBarrier> imagesOf(ref<const BarrierSet> set_, ResourceHandle handle_) {
			auto result = Vector<ImageBarrier> {};
			std::ranges::copy_if(set_.images, std::back_inserter(result), [&](const auto& b_) { return b_.view.handle == handle_; });
			return result;
		}

		Vector<BufferBarrier> buffersOf(ref<const BarrierSet> set_, ResourceHandle handle_) {
			auto result = Vector<BufferBarrier> {};
			std::ranges::copy_if(set_.buffers, std::back_inserter(result), [&](const auto& b_) { return b_.view.handle == handle_; });
			return result;
		}

		bool has(vk::AccessFlags2 flags_, vk::AccessFlagBits2 bit_) {
			return static_cast<bool>(flags_ & bit_);
		}

		bool has(vk::PipelineStageFlags2 flags_, vk::PipelineStageFlagBits2 bit_) {
			return static_cast<bool>(flags_ & bit_);
		}

		u32 positionOf(ref<const Vector<PassHandle>> ordered_, u32 pass_) {
			return static_cast<u32>(std::ranges::find_if(ordered_, [&](const auto& p_) { return p_.index == pass_; }) - ordered_.begin());
		}

		/** Positions of `passes_` in `ordered_` rise strictly. */
		bool inOrder(ref<const Vector<PassHandle>> ordered_, std::initializer_list<u32> passes_) {
			return std::ranges::is_sorted(
					passes_,
					std::ranges::less_equal {},
					[&](const u32 pass_) { return positionOf(ordered_, pass_); }
				) &&
				std::ranges::adjacent_find(
					passes_,
					std::ranges::equal_to {},
					[&](const u32 pass_) { return positionOf(ordered_, pass_); }
				) == passes_.end();
		}

		constexpr RestingState sampledRest { .layout = vk::ImageLayout::eShaderReadOnlyOptimal, .access = Access::eSampled };
	}

	TEST(NextGen, TwoPassHzbCull) {
		constexpr u32 mips = 4u;
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto hzb = builder.resource(
			"hzb",
			image(vk::Format::eR32Sfloat, mips),
			Lifetime::eHistory,
			Unwritten::eKeepLast,
			sampledRest
		);
		const auto depth = builder.resource("depth", image(vk::Format::eD32Sfloat), Lifetime::eTransient);
		const auto args1 = builder.resource("args1", buffer(), Lifetime::eTransient);
		const auto args2 = builder.resource("args2", buffer(), Lifetime::eTransient);

		builder.pass<NoBody>("cull1").kind(PassKind::eCompute).reads(builder.previous(hzb), Access::eSampled).writes(
			args1,
			Access::eStorageWrite
		);
		builder.pass<NoBody>("draw1").reads(args1, Access::eIndirectRead).writes(depth, Access::eDepthWrite);
		builder.pass<NoBody>("hzb0").kind(PassKind::eCompute).reads(depth, Access::eSampled).writes(mip(hzb, 0u), Access::eStorageWrite);
		for (u32 m = 1u; m < mips; ++m) {
			builder.pass<NoBody>(std::format("hzb{}", m)).kind(PassKind::eCompute).reads(mip(hzb, m - 1u), Access::eSampled).writes(
				mip(hzb, m),
				Access::eStorageWrite
			);
		}

		builder.pass<NoBody>("cull2").kind(PassKind::eCompute).reads(hzb, Access::eSampled).writes(args2, Access::eStorageWrite);
		builder.pass<NoBody>("draw2").reads(args2, Access::eIndirectRead).writes(depth, Access::eDepthWrite);
		constexpr u32 cull1 = 0u, draw1 = 1u, hzb0 = 2u, cull2 = 2u + mips, draw2 = 3u + mips;

		const auto graph = graphOf(decl);
		EXPECT_TRUE(decl.diagnostics.empty());
		EXPECT_TRUE(validate(graph).empty());
		const auto ordered = order(graph);
		ASSERT_EQ(ordered.size(), decl.passes.size());
		EXPECT_TRUE(inOrder(ordered, { cull1, draw1, hzb0, hzb0 + 1u, hzb0 + 2u, hzb0 + 3u, cull2, draw2 }));

		const auto barriers = deriveBarriers(ordered, graph);
		// Indirect reads wait on the culling compute writes.
		for (const auto& [draw, args] : { std::pair { draw1, args1 }, std::pair { draw2, args2 } }) {
			const auto found = buffersOf(barriers.beforePass[positionOf(ordered, draw)], args);
			ASSERT_EQ(found.size(), 1uz);
			EXPECT_TRUE(has(found[0].srcStage, vk::PipelineStageFlagBits2::eComputeShader));
			EXPECT_TRUE(has(found[0].srcAccess, vk::AccessFlagBits2::eShaderStorageWrite));
			EXPECT_TRUE(has(found[0].dstStage, vk::PipelineStageFlagBits2::eDrawIndirect));
			EXPECT_TRUE(has(found[0].dstAccess, vk::AccessFlagBits2::eIndirectCommandRead));
		}

		// Each chain step moves only its two mips: the source to sampled, the target to GENERAL.
		for (u32 m = 1u; m < mips; ++m) {
			const auto found = imagesOf(barriers.beforePass[positionOf(ordered, hzb0 + m)], hzb);
			ASSERT_EQ(found.size(), 2uz) << "mip " << m;
			for (const auto& barrier : found) {
				EXPECT_EQ(barrier.view.mips.count, 1u);
				if (barrier.view.mips.first == m - 1u) {
					EXPECT_EQ(barrier.oldLayout, vk::ImageLayout::eGeneral);
					EXPECT_EQ(barrier.newLayout, vk::ImageLayout::eShaderReadOnlyOptimal);
					EXPECT_TRUE(has(barrier.srcAccess, vk::AccessFlagBits2::eShaderStorageWrite));

				} else {
					EXPECT_EQ(barrier.view.mips.first, m);
					EXPECT_EQ(barrier.oldLayout, vk::ImageLayout::eShaderReadOnlyOptimal);
					EXPECT_EQ(barrier.newLayout, vk::ImageLayout::eGeneral);
				}
			}
		}
		// The second cull reads the new chain: only the last mip is still in GENERAL.
		const auto last = imagesOf(barriers.beforePass[positionOf(ordered, cull2)], hzb);
		ASSERT_EQ(last.size(), 1uz);
		EXPECT_EQ(last[0].view.mips.first, mips - 1u);
		EXPECT_EQ(last[0].view.mips.count, 1u);
		EXPECT_EQ(last[0].oldLayout, vk::ImageLayout::eGeneral);
		EXPECT_EQ(last[0].newLayout, vk::ImageLayout::eShaderReadOnlyOptimal);
	}

	TEST(NextGen, VsmPageChain) {
		constexpr u32 batches = 2u;
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto requests = builder.resource("vsm::requests", buffer(), Lifetime::eTransient);
		const auto pages = builder.resource("vsm::pages", buffer(), Lifetime::eTransient);
		const auto atlas = builder.resource(
			"vsm::atlas",
			image(vk::Format::eD32Sfloat, 1u, batches),
			Lifetime::ePersistent,
			Unwritten::eKeepLast,
			sampledRest
		);
		const auto lit = builder.resource("lit", image(vk::Format::eR16G16B16A16Sfloat), Lifetime::eTransient);

		builder.pass<NoBody>("mark").kind(PassKind::eCompute).writes(requests, Access::eStorageWrite);
		builder.pass<NoBody>("allocate").kind(PassKind::eCompute).reads(requests, Access::eStorageRead).
			writes(pages, Access::eStorageWrite);
		for (u32 b = 0u; b < batches; ++b) {
			builder.pass<NoBody>(std::format("render{}", b))
				.reads(pages, Access::eStorageRead)
				.writes(layer(atlas, b, vk::ImageAspectFlagBits::eDepth), Access::eDepthWrite);
		}

		builder.pass<NoBody>("lighting").reads(atlas, Access::eSampled).writes(lit, Access::eColorWrite);
		constexpr u32 mark = 0u, allocate = 1u, render0 = 2u, lighting = 2u + batches;

		const auto graph = graphOf(decl);
		EXPECT_TRUE(decl.diagnostics.empty());
		EXPECT_TRUE(validate(graph).empty());
		const auto ordered = order(graph);
		EXPECT_TRUE(inOrder(ordered, { mark, allocate, render0, render0 + 1u, lighting }));

		const auto barriers = deriveBarriers(ordered, graph);
		const auto request = buffersOf(barriers.beforePass[positionOf(ordered, allocate)], requests);
		ASSERT_EQ(request.size(), 1uz);
		EXPECT_TRUE(has(request[0].srcAccess, vk::AccessFlagBits2::eShaderStorageWrite));
		EXPECT_TRUE(has(request[0].dstAccess, vk::AccessFlagBits2::eShaderStorageRead));

		for (u32 b = 0u; b < batches; ++b) {
			const auto position = positionOf(ordered, render0 + b);
			const auto found = imagesOf(barriers.beforePass[position], atlas);
			ASSERT_EQ(found.size(), 1uz);
			// Persistent: the page batch keeps the other pages, so it leaves the resting layout instead of discarding.
			EXPECT_EQ(found[0].view.layers.first, b);
			EXPECT_EQ(found[0].view.layers.count, 1u);
			EXPECT_EQ(found[0].oldLayout, vk::ImageLayout::eShaderReadOnlyOptimal);
			EXPECT_EQ(found[0].newLayout, vk::ImageLayout::eDepthStencilAttachmentOptimal);
			const auto ops = deriveLoadStore(ordered, graph, position, layer(atlas, b, vk::ImageAspectFlagBits::eDepth));
			EXPECT_EQ(ops.load, vk::AttachmentLoadOp::eLoad);
			EXPECT_EQ(ops.store, vk::AttachmentStoreOp::eStore);
		}

		const auto sampled = imagesOf(barriers.beforePass[positionOf(ordered, lighting)], atlas);
		ASSERT_FALSE(sampled.empty());
		for (const auto& barrier : sampled) {
			EXPECT_EQ(barrier.oldLayout, vk::ImageLayout::eDepthStencilAttachmentOptimal);
			EXPECT_EQ(barrier.newLayout, vk::ImageLayout::eShaderReadOnlyOptimal);
		}
	}

	TEST(NextGen, TlasBuildFromCulledInstances) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto instances = builder.resource(
			"instances",
			BufferDesc {
				SizeRule {
					.mode = SizeRule::Mode::eSceneCount, .bytes = 0, .stride = 64, .countName = "instances", .capacity = 1024,
					.growth = 1.5F
				}
			},
			Lifetime::eTransient
		);
		const auto blas = builder.import(
			"blas",
			SetDesc { .name = "blas", .elements = ResourceKind::eAccelerationStructure },
			RestingState {
				.layout = vk::ImageLayout::eUndefined, .access = Access::eAccelRead
			}
		);
		const auto tlas = builder.resource(
			"tlas",
			AccelDesc {
				.topLevel = true,
				.maxInstances = SizeRule {
					.mode = SizeRule::Mode::eSceneCount, .bytes = 0, .stride = 0, .countName = "instances", .capacity = 1024, .growth = 1.5F
				}
			},
			Lifetime::eTransient
		);
		const auto shadow = builder.resource("shadow", image(vk::Format::eR8Unorm), Lifetime::eTransient);

		builder.pass<NoBody>("cull").kind(PassKind::eCompute).writes(instances, Access::eStorageWrite);
		builder.pass<NoBody>("build").kind(PassKind::eCompute).reads(instances, Access::eAccelBuildInput).reads(
			blas,
			Access::eAccelBuildInput
		).writes(tlas, Access::eAccelBuild);
		builder.pass<NoBody>("rayQuery").kind(PassKind::eCompute).reads(tlas, Access::eAccelRead).writes(shadow, Access::eStorageWrite);

		const auto& instanceDesc = std::get<BufferDesc>(decl.resources[instances.index].desc);
		const auto declared = instanceDesc;
		EXPECT_LT(resolve(instanceDesc.size, 1000u), resolve(instanceDesc.size, 4000u));
		EXPECT_EQ(instanceDesc, declared);
		EXPECT_EQ(std::get<AccelDesc>(decl.resources[tlas.index].desc).maxInstances.countName, instanceDesc.size.countName);

		const auto graph = graphOf(decl);
		EXPECT_TRUE(decl.diagnostics.empty());
		EXPECT_TRUE(validate(graph).empty());
		const auto ordered = order(graph);
		EXPECT_TRUE(inOrder(ordered, { 0u, 1u, 2u }));

		const auto barriers = deriveBarriers(ordered, graph);
		const auto inputs = buffersOf(barriers.beforePass[1], instances);
		ASSERT_EQ(inputs.size(), 1uz);
		EXPECT_EQ(inputs[0].dstStage, vk::PipelineStageFlags2 { vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR });
		EXPECT_EQ(inputs[0].dstAccess, vk::AccessFlags2 { vk::AccessFlagBits2::eShaderRead });
		// A set is externally owned: one access declaration, no barrier.
		EXPECT_TRUE(buffersOf(barriers.beforePass[1], blas).empty());
		const auto built = buffersOf(barriers.beforePass[2], tlas);
		ASSERT_EQ(built.size(), 1uz);
		EXPECT_EQ(built[0].srcStage, vk::PipelineStageFlags2 { vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR });
		EXPECT_TRUE(has(built[0].srcAccess, vk::AccessFlagBits2::eAccelerationStructureWriteKHR));
		EXPECT_EQ(built[0].dstStage, vk::PipelineStageFlags2 { vk::PipelineStageFlagBits2::eComputeShader });
		EXPECT_EQ(built[0].dstAccess, vk::AccessFlags2 { vk::AccessFlagBits2::eAccelerationStructureReadKHR });
	}

	TEST(NextGen, TlasTracedByRayTracingPass) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto tlas = builder.resource(
			"tlas",
			AccelDesc {
				.topLevel = true,
				.maxInstances = SizeRule {
					.mode = SizeRule::Mode::eFixed, .bytes = 0, .stride = 0, .countName = {}, .capacity = 64, .growth = 1.F
				}
			},
			Lifetime::eTransient
		);
		const auto shadow = builder.resource("shadow", image(vk::Format::eR8Unorm), Lifetime::eTransient);

		builder.pass<NoBody>("build").kind(PassKind::eCompute).writes(tlas, Access::eAccelBuild);
		builder.pass<NoBody>("trace").kind(PassKind::eRayTracing).reads(tlas, Access::eAccelRead).writes(shadow, Access::eStorageWrite);

		const auto graph = graphOf(decl);
		EXPECT_TRUE(decl.diagnostics.empty());
		EXPECT_TRUE(validate(graph).empty());
		const auto barriers = deriveBarriers(order(graph), graph);
		const auto traced = buffersOf(barriers.beforePass[1], tlas);
		ASSERT_EQ(traced.size(), 1uz);
		EXPECT_EQ(traced[0].dstStage, vk::PipelineStageFlags2 { vk::PipelineStageFlagBits2::eRayTracingShaderKHR });
		EXPECT_EQ(traced[0].dstAccess, vk::AccessFlags2 { vk::AccessFlagBits2::eAccelerationStructureReadKHR });
	}

	TEST(NextGen, TlasUpdateReadsPreviousTlas) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto rule = SizeRule {
			.mode = SizeRule::Mode::eFixed, .bytes = 0, .stride = 0, .countName = {}, .capacity = 64, .growth = 1.F
		};
		const auto tlas = builder.resource("tlas", AccelDesc { .topLevel = true, .maxInstances = rule }, Lifetime::eTransient);
		const auto refit = builder.resource("refit", AccelDesc { .topLevel = true, .maxInstances = rule }, Lifetime::eTransient);

		builder.pass<NoBody>("build").kind(PassKind::eCompute).writes(tlas, Access::eAccelBuild);
		builder.pass<NoBody>("update").kind(PassKind::eCompute).reads(tlas, Access::eAccelBuildInput).writes(refit, Access::eAccelBuild);

		const auto graph = graphOf(decl);
		EXPECT_TRUE(decl.diagnostics.empty());
		EXPECT_TRUE(validate(graph).empty());
		const auto barriers = deriveBarriers(order(graph), graph);
		const auto source = buffersOf(barriers.beforePass[1], tlas);
		ASSERT_EQ(source.size(), 1uz);
		EXPECT_EQ(source[0].dstStage, vk::PipelineStageFlags2 { vk::PipelineStageFlagBits2::eAccelerationStructureBuildKHR });
		EXPECT_EQ(source[0].dstAccess, vk::AccessFlags2 { vk::AccessFlagBits2::eAccelerationStructureReadKHR });
	}

	TEST(NextGen, DepthPeelFourLayers) {
		constexpr u32 layers = 4u;
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		builder.repeat(
			layers,
			[](ref<GroupBuilder> group_, const u32 i_) {
				const auto depth = group_.pingPong("peel::depth", image(vk::Format::eD32Sfloat));
				auto pass = group_.pass<NoBody>("peel");
				if (i_ > 0u) {
					pass.reads(view(depth.read, Range { 0u, 1u }, Range { 0u, 1u }, vk::ImageAspectFlagBits::eDepth), Access::eSampled);
				}

				std::ignore = pass.writes(depth.write, Access::eDepthWrite);
			}
		);

		const auto graph = graphOf(decl);
		EXPECT_TRUE(decl.diagnostics.empty());
		// Layer 0 has no previous depth to peel against, so its pass declares no reads.
		EXPECT_TRUE(decl.passes[0].reads.empty());
		EXPECT_TRUE(validate(graph).empty());
		ASSERT_EQ(decl.passes.size(), layers);
		for (u32 i = 1u; i < layers; ++i) {
			ASSERT_EQ(decl.passes[i].reads.size(), 1uz);
			EXPECT_EQ(decl.passes[i].reads[0].version, decl.passes[i - 1u].writes[0].version);
		}

		const auto ordered = order(graph);
		EXPECT_TRUE(inOrder(ordered, { 0u, 1u, 2u, 3u }));

		const auto barriers = deriveBarriers(ordered, graph);
		for (u32 i = 1u; i < layers; ++i) {
			const auto& set = barriers.beforePass[positionOf(ordered, i)];
			const auto read = imagesOf(set, decl.passes[i].reads[0].view.handle);
			ASSERT_EQ(read.size(), 1uz);
			EXPECT_EQ(read[0].oldLayout, vk::ImageLayout::eDepthStencilAttachmentOptimal);
			EXPECT_EQ(read[0].newLayout, vk::ImageLayout::eShaderReadOnlyOptimal);
			const auto written = imagesOf(set, decl.passes[i].writes[0].view.handle);
			ASSERT_EQ(written.size(), 1uz);
			// The second layer is the first use of its buffer; later layers overwrite what two layers back sampled.
			EXPECT_EQ(written[0].oldLayout, i == 1u ? vk::ImageLayout::eUndefined : vk::ImageLayout::eShaderReadOnlyOptimal);
			EXPECT_EQ(written[0].newLayout, vk::ImageLayout::eDepthStencilAttachmentOptimal);
		}
	}

	TEST(NextGen, RadianceCascadeMerge) {
		constexpr u32 cascades = 4u;
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto atlas = builder.resource("cascades", image(vk::Format::eR16G16B16A16Sfloat, 1u, cascades), Lifetime::eTransient);

		builder.pass<NoBody>("trace").kind(PassKind::eCompute).writes(atlas, Access::eStorageWrite);
		for (u32 i = cascades - 1u; i-- > 0u;) {
			builder.pass<NoBody>(std::format("merge{}", i)).kind(PassKind::eCompute).reads(layer(atlas, i + 1u), Access::eSampled).writes(
				layer(atlas, i),
				Access::eStorageWrite
			);
		}
		// merge i is pass 1 + (cascades - 2 - i).
		const auto mergeOf = [](const u32 i_) { return 1u + (cascades - 2u - i_); };

		const auto graph = graphOf(decl);
		EXPECT_TRUE(decl.diagnostics.empty());
		EXPECT_TRUE(validate(graph).empty());
		const auto ordered = order(graph);
		EXPECT_TRUE(inOrder(ordered, { 0u, mergeOf(2u), mergeOf(1u), mergeOf(0u) }));

		const auto barriers = deriveBarriers(ordered, graph);
		for (u32 i = 0u; i + 1u < cascades; ++i) {
			const auto found = imagesOf(barriers.beforePass[positionOf(ordered, mergeOf(i))], atlas);
			ASSERT_EQ(found.size(), 2uz) << "merge " << i;
			for (const auto& barrier : found) {
				EXPECT_EQ(barrier.view.layers.count, 1u);
				EXPECT_EQ(barrier.oldLayout, vk::ImageLayout::eGeneral);
				if (barrier.view.layers.first == i + 1u) {
					EXPECT_EQ(barrier.newLayout, vk::ImageLayout::eShaderReadOnlyOptimal);

				} else {
					EXPECT_EQ(barrier.view.layers.first, i);
					EXPECT_EQ(barrier.newLayout, vk::ImageLayout::eGeneral);
					EXPECT_TRUE(has(barrier.srcAccess, vk::AccessFlagBits2::eShaderStorageWrite));
				}
			}
		}
	}

	TEST(NextGen, MicropolyAtomicRaster) {
		const auto visibility = image(vk::Format::eR64Uint); {
			auto decl = Declaration {};
			auto builder = BlockBuilder { decl };
			const auto vis = builder.resource("visibility", visibility, Lifetime::eTransient, Unwritten::eClear);
			builder.diverge("raster", 2u)
				.branch(
					0u,
					[&](ref<GroupBuilder> group_) {
						std::ignore = group_.pass<NoBody>("software").kind(PassKind::eCompute).writes(vis, Access::eAtomic);
					}
				)
				.branch(1u, [&](ref<GroupBuilder> group_) { std::ignore = group_.pass<NoBody>("hardware").writes(vis, Access::eAtomic); });

			const auto diags = checkZones(graphOf(decl));
			ASSERT_EQ(diags.size(), 1uz);
			EXPECT_EQ(engine::diag::formatCode(diags[0].code()->code), "RG0005");
		} {
			auto decl = Declaration {};
			auto builder = BlockBuilder { decl };
			const auto vis = builder.resource("visibility", visibility, Lifetime::eTransient, Unwritten::eClear);
			const auto color = builder.resource("color", image(vk::Format::eR16G16B16A16Sfloat), Lifetime::eTransient);
			auto software = Opt<Version> {};
			builder.diverge("raster", 2u)
				.branch(
					0u,
					[&](ref<GroupBuilder> group_) {
						software = group_.pass<NoBody>("software").kind(PassKind::eCompute).writes(vis, Access::eAtomic);
					}
				)
				.branch(
					1u,
					[&](ref<GroupBuilder> group_) {
						// Binds the software version, so the hardware raster continues it.
						std::ignore = group_.pass<NoBody>("hardware").reads(*software, Access::eStorageRead).writes(vis, Access::eAtomic);
					}
				);
			builder.pass<NoBody>("resolve").kind(PassKind::eCompute).reads(vis, Access::eStorageRead).writes(color, Access::eStorageWrite);

			const auto graph = graphOf(decl);
			EXPECT_TRUE(checkZones(graph).empty());
			EXPECT_TRUE(validate(graph).empty());
			const auto ordered = order(graph);
			EXPECT_TRUE(inOrder(ordered, { 0u, 1u, 2u }));

			const auto barriers = deriveBarriers(ordered, graph);
			const auto found = imagesOf(barriers.beforePass[positionOf(ordered, 1u)], vis);
			ASSERT_EQ(found.size(), 1uz);
			EXPECT_EQ(found[0].oldLayout, vk::ImageLayout::eGeneral);
			EXPECT_EQ(found[0].newLayout, vk::ImageLayout::eGeneral);
			EXPECT_TRUE(has(found[0].srcStage, vk::PipelineStageFlagBits2::eComputeShader));
			EXPECT_TRUE(has(found[0].dstStage, vk::PipelineStageFlagBits2::eFragmentShader));
			EXPECT_TRUE(has(found[0].srcAccess, vk::AccessFlagBits2::eShaderStorageWrite));
			EXPECT_TRUE(has(found[0].dstAccess, vk::AccessFlagBits2::eShaderStorageWrite));
		}
	}
}
