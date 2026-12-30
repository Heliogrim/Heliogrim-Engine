#include "../pch.h"

/**/

import Engine.Common;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;

using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	[[nodiscard]] ImageDesc baseImage() {
		return ImageDesc {
			.format = vk::Format::eR8G8B8A8Unorm,
			.extent = ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { 64uL, 64uL, 1uL }, .scale = 1.F },
			.layers = 1uL,
			.mips = 1uL,
			.samples = vk::SampleCountFlagBits::e1,
			.clear = None
		};
	}

	[[nodiscard]] SizeRule baseSize() {
		return SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = 256uLL, .stride = 4uLL, .countName = "items", .capacity = 8uLL, .growth = 2.F };
	}

	[[nodiscard]] u64 hashOf(ImageDesc desc_) {
		return descriptionHash(ResourceDesc { std::move(desc_) });
	}

	[[nodiscard]] u64 hashOf(BufferDesc desc_) {
		return descriptionHash(ResourceDesc { std::move(desc_) });
	}
}

TEST(PersistentStoreHash, EqualDescriptionsHashEqual) {
	EXPECT_EQ(hashOf(baseImage()), hashOf(baseImage()));
	EXPECT_EQ(hashOf(BufferDesc { baseSize() }), hashOf(BufferDesc { baseSize() }));
}

TEST(PersistentStoreHash, EveryImageFieldChangesHash) {

	const auto base = hashOf(baseImage());

	auto format = baseImage();
	format.format = vk::Format::eB8G8R8A8Unorm;
	EXPECT_NE(hashOf(format), base);

	auto mode = baseImage();
	mode.extent.mode = ExtentRule::Mode::eTargetRelative;
	EXPECT_NE(hashOf(mode), base);

	auto fixed = baseImage();
	fixed.extent.fixed.x = 65uL;
	EXPECT_NE(hashOf(fixed), base);

	auto fixedY = baseImage();
	fixedY.extent.fixed.y = 65uL;
	EXPECT_NE(hashOf(fixedY), base);

	auto fixedZ = baseImage();
	fixedZ.extent.fixed.z = 2uL;
	EXPECT_NE(hashOf(fixedZ), base);

	auto scale = baseImage();
	scale.extent.scale = 0.5F;
	EXPECT_NE(hashOf(scale), base);

	auto layers = baseImage();
	layers.layers = 2uL;
	EXPECT_NE(hashOf(layers), base);

	auto mips = baseImage();
	mips.mips = 2uL;
	EXPECT_NE(hashOf(mips), base);

	auto samples = baseImage();
	samples.samples = vk::SampleCountFlagBits::e4;
	EXPECT_NE(hashOf(samples), base);
}

TEST(PersistentStoreHash, EverySizeRuleFieldChangesHash) {

	const auto base = hashOf(BufferDesc { baseSize() });

	auto mode = baseSize();
	mode.mode = SizeRule::Mode::eSceneCount;
	EXPECT_NE(hashOf(BufferDesc { mode }), base);

	auto bytes = baseSize();
	bytes.bytes = 512uLL;
	EXPECT_NE(hashOf(BufferDesc { bytes }), base);

	auto stride = baseSize();
	stride.stride = 8uLL;
	EXPECT_NE(hashOf(BufferDesc { stride }), base);

	auto name = baseSize();
	name.countName = "other";
	EXPECT_NE(hashOf(BufferDesc { name }), base);

	auto capacity = baseSize();
	capacity.capacity = 16uLL;
	EXPECT_NE(hashOf(BufferDesc { capacity }), base);

	auto growth = baseSize();
	growth.growth = 4.F;
	EXPECT_NE(hashOf(BufferDesc { growth }), base);

	auto tile = baseSize();
	tile.tile = 64uL;
	EXPECT_NE(hashOf(BufferDesc { tile }), base);
}

TEST(PersistentStoreHash, AccelFieldsChangeHash) {

	const auto base = descriptionHash(ResourceDesc { AccelDesc { .topLevel = true, .maxInstances = baseSize() } });

	EXPECT_NE(descriptionHash(ResourceDesc { AccelDesc { .topLevel = false, .maxInstances = baseSize() } }), base);

	auto capacity = baseSize();
	capacity.capacity = 99uLL;
	EXPECT_NE(descriptionHash(ResourceDesc { AccelDesc { .topLevel = true, .maxInstances = capacity } }), base);
}

TEST(PersistentStoreRelative, ImageFollowsExtentMode) {

	auto image = baseImage();
	EXPECT_FALSE(PersistentStore::isTargetRelative(ResourceDesc { image }));

	image.extent.mode = ExtentRule::Mode::eTargetRelative;
	EXPECT_TRUE(PersistentStore::isTargetRelative(ResourceDesc { image }));
}

TEST(PersistentStoreRelative, BufferAndAccelFollowSizeMode) {

	auto size = baseSize();
	EXPECT_FALSE(PersistentStore::isTargetRelative(ResourceDesc { BufferDesc { size } }));
	EXPECT_FALSE(PersistentStore::isTargetRelative(ResourceDesc { AccelDesc { .topLevel = true, .maxInstances = size } }));

	for (const auto mode : { SizeRule::Mode::ePerTargetPixel, SizeRule::Mode::ePerTargetTile }) {
		size.mode = mode;
		EXPECT_TRUE(PersistentStore::isTargetRelative(ResourceDesc { BufferDesc { size } }));
		EXPECT_TRUE(PersistentStore::isTargetRelative(ResourceDesc { AccelDesc { .topLevel = true, .maxInstances = size } }));
	}
}
