#include "pch.h"

/**/

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;

using namespace hg::engine::render::graph;
using namespace hg;

namespace RenderGraph {
	namespace {
		ImageDesc makeImage() {
			return ImageDesc {
				.format = vk::Format::eR16G16B16A16Sfloat,
				.extent = ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = math::uivec3 { 0, 0, 0 }, .scale = 1.F },
				.layers = 1,
				.mips = 1,
				.samples = vk::SampleCountFlagBits::e1,
				.clear = None
			};
		}
	}

	TEST(Vocabulary, FeatureIdInternsByName) {
		const auto a = feature(StringView { std::string { "iblDiffuse" } });
		const auto b = feature("iblDiffuse");
		EXPECT_EQ(a, b);
		EXPECT_EQ(std::hash<FeatureId> {}(a), std::hash<FeatureId> {}(b));
		EXPECT_NE(a, feature("iblSpecular"));
	}

	TEST(Vocabulary, FixedSizeIgnoresTheCount) {
		EXPECT_EQ(resolve(fixedSize(48uLL), 0uLL), 48uLL);
		EXPECT_EQ(resolve(fixedSize(48uLL), 1000uLL), 48uLL);
	}

	TEST(Vocabulary, CompatibleRejectsSampleMismatch) {
		auto a = makeImage();
		auto b = makeImage();
		b.samples = vk::SampleCountFlagBits::e4;
		EXPECT_FALSE(compatible(a, b));
	}

	TEST(Vocabulary, CompatibleComparesFixedExtentsAndRelativeScales) {
		auto a = makeImage();
		auto b = makeImage();
		b.extent.scale = 0.5F;
		EXPECT_FALSE(compatible(a, b));

		a.extent = ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { 64, 64, 1 }, .scale = 1.F };
		b.extent = a.extent;
		EXPECT_TRUE(compatible(a, b));
		b.extent.fixed = math::uivec3 { 128, 64, 1 };
		EXPECT_FALSE(compatible(a, b));
	}

	TEST(Vocabulary, CompatibleAcceptsEqualDescs) {
		EXPECT_TRUE(compatible(makeImage(), makeImage()));
	}

	TEST(Vocabulary, KeepLastRequiresPersistentOrHistory) {
		EXPECT_FALSE(validUnwritten(Unwritten::eKeepLast, Lifetime::eTransient));
		EXPECT_TRUE(validUnwritten(Unwritten::eKeepLast, Lifetime::eHistory));
		EXPECT_TRUE(validUnwritten(Unwritten::eClear, Lifetime::eTransient));
	}

	TEST(Vocabulary, ViewsOfDifferentMipsDoNotOverlap) {
		auto a = whole(ResourceHandle { 1 });
		auto b = a;
		a.mips = Range { 0, 1 };
		b.mips = Range { 1, 1 };
		EXPECT_FALSE(overlaps(a, b));
	}

	TEST(Vocabulary, WholeViewOverlapsEveryMip) {
		auto a = whole(ResourceHandle { 1 });
		auto b = a;
		b.mips = Range { 3, 1 };
		EXPECT_TRUE(overlaps(a, b));
	}

	TEST(Vocabulary, SceneCountSizeGrowsWithoutChangingDesc) {
		const auto desc = BufferDesc {
			.size = SizeRule {
				.mode = SizeRule::Mode::eSceneCount, .bytes = 0, .stride = 64, .countName = "instances", .capacity = 256,
				.growth = 2.F
			}
		};
		const auto copy = desc;
		const auto small = resolve(desc.size, 1000);
		const auto large = resolve(desc.size, 5000);
		EXPECT_EQ(small, 64uLL * 1024uLL);
		EXPECT_EQ(large, 64uLL * 8192uLL);
		EXPECT_EQ(desc, copy);
	}

	TEST(Vocabulary, TileSizeCountsStartedTiles) {
		const auto size = SizeRule { .mode = SizeRule::Mode::ePerTargetTile, .stride = 8, .tile = 64 };
		const auto bytesAt = [&](const u32 width_, const u32 height_) {
			return resolve(size, countOf({}, size, TargetExtent { .extent = math::uivec3 { width_, height_, 1 } }));
		};
		EXPECT_EQ(bytesAt(64, 64), 8uLL);
		EXPECT_EQ(bytesAt(65, 64), 16uLL);
		EXPECT_EQ(bytesAt(2560, 1440), 8uLL * 40uLL * 23uLL);
	}

	TEST(Vocabulary, ResolveClampsInvalidScaleAndGrowth) {
		auto rule = ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = math::uivec3 { 0, 0, 0 }, .scale = -2.F };
		const auto target = TargetExtent { .extent = math::uivec3 { 1920, 1080, 1 } };
		EXPECT_EQ(resolve(rule, target), (math::uivec3 { 1, 1, 1 }));
		rule.scale = std::numeric_limits<float>::quiet_NaN();
		EXPECT_EQ(resolve(rule, target), (math::uivec3 { 1, 1, 1 }));
		rule.scale = 1e30F;
		EXPECT_EQ(resolve(rule, target).x, std::numeric_limits<u32>::max());

		auto size = SizeRule {
			.mode = SizeRule::Mode::eSceneCount, .bytes = 0, .stride = 4, .countName = {}, .capacity = 8, .growth = 0.F
		};
		EXPECT_EQ(resolve(size, 100), 400uLL);
		size.growth = 1e30F;
		EXPECT_EQ(resolve(size, 100), 400uLL);
	}

	TEST(Vocabulary, HostReadMapsToHostStageAndAccess) {
		EXPECT_EQ(stageOf(PassKind::eGraphics, Access::eHostRead), vk::PipelineStageFlags2 { vk::PipelineStageFlagBits2::eHost });
		EXPECT_EQ(accessOf(Access::eHostRead), vk::AccessFlags2 { vk::AccessFlagBits2::eHostRead });
		EXPECT_FALSE(isWriteAccess(Access::eHostRead));
	}
}
