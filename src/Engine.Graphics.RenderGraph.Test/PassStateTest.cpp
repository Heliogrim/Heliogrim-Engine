#include "pch.h"

/**/

import Engine.Accel.Effect;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.Types;

using namespace hg::engine::render::graph;
using namespace hg;

namespace gfx = hg::engine::graphics;

namespace RenderGraph {
	namespace {
		struct NoBody {};

		ImageDesc image(vk::Format format_, u32 layers_ = 1u, vk::SampleCountFlagBits samples_ = vk::SampleCountFlagBits::e1) {
			return ImageDesc {
				.format = format_,
				.extent = ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = math::uivec3 { 0, 0, 0 }, .scale = 1.F },
				.layers = layers_,
				.mips = 1,
				.samples = samples_,
				.clear = None
			};
		}

		EffectRef makeEffect() {
			return make_smr<const engine::accel::AccelerationEffect>(
				new engine::accel::AccelerationEffect { Guid {}, String { "state" }, Vector<smr<engine::accel::Stage>> {} }
			);
		}

		ExpandedGraph graphOf(ref<const Declaration> decl_) {
			auto graph = ExpandedGraph {};
			graph.declaration = decl_;
			graph.live.assign(decl_.passes.size(), true);
			return graph;
		}

		auto statesOf(ref<const Declaration> decl_) {
			const auto graph = graphOf(decl_);
			return derivePassStates(order(graph), graph);
		}

		void expectError(const auto& result_, StringView key_) {
			ASSERT_FALSE(result_.has_value());
			ASSERT_EQ(result_.error().size(), 1uLL);
			EXPECT_EQ(result_.error()[0].code()->key, key_);
		}

		/** One pass writing one colour target of `layers_` layers. */
		Declaration colourPass(u32 layers_, auto&& configure_) {
			auto decl = Declaration {};
			auto builder = BlockBuilder { decl };
			const auto a = builder.resource("a", image(vk::Format::eR8G8B8A8Unorm, layers_), Lifetime::eTransient);
			auto pass = builder.pass<NoBody>("p");
			pass.effect(makeEffect());
			configure_(pass);
			pass.writes(a, Access::eColorWrite);
			return decl;
		}
	}

	TEST(PassState, ColourFormatsFollowWriteOrder) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto a = builder.resource("a", image(vk::Format::eR16G16Sfloat), Lifetime::eTransient);
		const auto b = builder.resource("b", image(vk::Format::eR8G8B8A8Unorm), Lifetime::eTransient);
		builder.pass<NoBody>("p").effect(makeEffect()).writes(a, Access::eColorWrite).pass().writes(b, Access::eColorWrite);

		const auto states = statesOf(decl);
		ASSERT_TRUE(states.has_value());
		const auto expected = Vector<gfx::TextureFormat> { gfx::TextureFormat::eR16G16Sfloat, gfx::TextureFormat::eR8G8B8A8Unorm };
		EXPECT_EQ((*states)[0].colorFormats, expected);
	}

	TEST(PassState, DepthAndSamples) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto a = builder.resource("a", image(vk::Format::eR8G8B8A8Unorm, 1u, vk::SampleCountFlagBits::e4), Lifetime::eTransient);
		const auto d = builder.resource("d", image(vk::Format::eD32Sfloat, 1u, vk::SampleCountFlagBits::e4), Lifetime::eTransient);
		builder.pass<NoBody>("p").effect(makeEffect()).writes(a, Access::eColorWrite).pass().writes(d, Access::eDepthWrite);

		const auto states = statesOf(decl);
		ASSERT_TRUE(states.has_value());
		EXPECT_EQ((*states)[0].depthFormat, gfx::TextureFormat::eD32Sfloat);
		EXPECT_EQ((*states)[0].samples, 4u);
	}

	TEST(PassState, ViewMaskFromPass) {
		const auto decl = colourPass(6u, [](auto& pass_) { pass_.views(0x3FuL); });
		const auto states = statesOf(decl);
		ASSERT_TRUE(states.has_value());
		EXPECT_EQ((*states)[0].viewMask, 0x3FuL);
	}

	TEST(PassState, ViewMaskBitWidthBoundary) {
		expectError(statesOf(colourPass(1u, [](auto& pass_) { pass_.views(0x3uL); })), "view-mask-exceeds-layers");

		const auto decl = colourPass(3u, [](auto& pass_) { pass_.views(0x5uL); });
		const auto states = statesOf(decl);
		ASSERT_TRUE(states.has_value());
		EXPECT_EQ((*states)[0].viewMask, 0x5uL);
	}

	TEST(PassState, RemainingLayersRangeFails) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto a = builder.resource("a", image(vk::Format::eR8G8B8A8Unorm, 6u), Lifetime::eTransient);
		builder.pass<NoBody>("p").effect(makeEffect()).views(0x3FuL).writes(
			ResourceView {
				.handle = a, .mips = Range { 0u, 1u }, .layers = Range { 2u, Range::remaining }, .aspect = vk::ImageAspectFlagBits::eColor
			},
			Access::eColorWrite
		);
		expectError(statesOf(decl), "view-mask-exceeds-layers");
	}

	TEST(PassState, DepthReadSetsDepthAndStencil) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto d = builder.resource("d", image(vk::Format::eD32SfloatS8Uint), Lifetime::eTransient);
		builder.pass<NoBody>("p").effect(makeEffect()).reads(d, Access::eDepthRead);

		const auto states = statesOf(decl);
		ASSERT_TRUE(states.has_value());
		EXPECT_EQ((*states)[0].depthFormat, gfx::TextureFormat::eD32SfloatS8Uint);
		EXPECT_EQ((*states)[0].stencilFormat, gfx::TextureFormat::eD32SfloatS8Uint);
	}

	TEST(PassState, PassWithoutEffectStillGetsAttachmentState) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto a = builder.resource("a", image(vk::Format::eR8G8B8A8Unorm, 2u), Lifetime::eTransient);
		builder.pass<NoBody>("p").views(0x3uL).writes(a, Access::eColorWrite);

		const auto states = statesOf(decl);
		ASSERT_TRUE(states.has_value());
		ASSERT_EQ(states->size(), 1uLL);
		ASSERT_EQ((*states)[0].colorFormats.size(), 1uLL);
		EXPECT_EQ((*states)[0].colorFormats[0], gfx::TextureFormat::eR8G8B8A8Unorm);
		EXPECT_EQ((*states)[0].viewMask, 0x3uL);
	}

	TEST(PassState, ViewRangeLeavesMaskZero) {
		const auto decl = colourPass(6u, [](auto& pass_) { pass_.views(ViewRange { 6u }); });
		const auto states = statesOf(decl);
		ASSERT_TRUE(states.has_value());
		EXPECT_EQ((*states)[0].viewMask, 0uL);
	}

	TEST(PassState, ViewRangeWiderThanLayersFails) {
		const auto decl = colourPass(1u, [](auto& pass_) { pass_.views(ViewRange { 6u }); });
		expectError(statesOf(decl), "view-mask-exceeds-layers");
	}

	TEST(PassState, MixedSamplesFails) {
		auto decl = Declaration {};
		auto builder = BlockBuilder { decl };
		const auto a = builder.resource("a", image(vk::Format::eR8G8B8A8Unorm), Lifetime::eTransient);
		const auto d = builder.resource("d", image(vk::Format::eD32Sfloat, 1u, vk::SampleCountFlagBits::e4), Lifetime::eTransient);
		builder.pass<NoBody>("p").effect(makeEffect()).writes(a, Access::eColorWrite).pass().writes(d, Access::eDepthWrite);

		expectError(statesOf(decl), "mixed-attachment-samples");
	}

	TEST(PassState, RasterFromPass) {
		const auto decl = colourPass(1u, [](auto& pass_) { pass_.raster({ .depthCompareOp = engine::accel::DepthCompareOp::eLess }); });
		const auto states = statesOf(decl);
		ASSERT_TRUE(states.has_value());
		EXPECT_EQ((*states)[0].raster.depthCompareOp, engine::accel::DepthCompareOp::eLess);
	}

	TEST(PassState, BlendCountMismatchFails) {
		const auto decl = colourPass(1u, [](auto& pass_) { pass_.raster({ .blend = { {}, {} } }); });
		expectError(statesOf(decl), "blend-count-mismatch");
	}
}
