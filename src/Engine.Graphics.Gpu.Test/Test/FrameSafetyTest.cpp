#include "../pch.h"

/**/

#include "../Harness/EditorSceneBoot.hpp"
#include "../Harness/HostBuffer.hpp"

#include <Editor.Assets.Default/Meshes/Default.hpp>
#include <Editor.Assets.Default/Textures/Default.hpp>

import Engine.Assets.Database;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Loader;
import Engine.Resource;
import Heliogrim;
import std;

using namespace hg;
using namespace hg::test::gpu;

// Issue #372: a partial upload must not discard pages of the same mip that earlier uploads streamed.
TEST_F(EditorSceneBoot, PartialUploadKeepsEarlierPages) {
	using namespace hg::engine;

	/* Readback needs TRANSFER_SRC on the pooled atlas; the pool is per fixture, so no reset is needed */
	_pool->setExtraImageUsage(vk::ImageUsageFlagBits::eTransferSrc);

	const auto asset = editor::assets::texture::get_default_brand();
	ASSERT_TRUE(asset.has_value());

	auto resource = ResourceManager::get()->loader().loadImmediately<assets::TextureAsset, graphics::TextureResource>(
		static_cast<ptr<assets::TextureAsset>>(asset.value().get()),
		graphics::loader::TextureLoadOptions { graphics::loader::TextureLoadDataFlagBits::eLazyDataLoading }
	);
	ASSERT_NE(resource.get(), nullptr);

	auto* sparse = static_cast<ptr<graphics::SparseTextureView>>(nullptr);
	{
		const auto guard = resource->acquire(resource::ResourceUsageFlag::eRead);
		sparse = const_cast<ptr<graphics::SparseTextureView>>(Cast<graphics::SparseTextureView>(guard.imm()->get()));
	}
	ASSERT_NE(sparse, nullptr);

	const auto granularity = sparse->owner()->granularity();
	ASSERT_GE(sparse->extent().x, 2uL * granularity.x) << "default texture has no second page in mip 0";
	ASSERT_LT(0uL, sparse->owner()->mipTailFirstLod());

	const auto page = [&](const u32 x_) {
		return graphics::cache::TextureSubResource {
			0uL, 0uL, math::uivec3 { x_ * granularity.x, 0uL, 0uL }, math::uivec3 { granularity.x, granularity.y, 1uL }
		};
	};

	/* All of page A (at most 4 bytes per texel) */
	const auto readTexel = [&]() {
		HostBuffer out { device(), static_cast<u64>(granularity.x) * granularity.y * 4uLL, VK_BUFFER_USAGE_TRANSFER_DST_BIT };
		std::ranges::fill(out.words(), 0uL);

		auto pool = graphics::CommandPool { device()->graphicsQueue() };
		pool.setup();
		auto cmd = pool.make();
		cmd.begin();

		const auto image = sparse->owner()->vkImage();
		const auto range = vk::ImageSubresourceRange { vk::ImageAspectFlagBits::eColor, 0uL, 1uL, 0uL, 1uL };
		const auto toSrc = vk::ImageMemoryBarrier {
			vk::AccessFlagBits::eShaderRead, vk::AccessFlagBits::eTransferRead, vk::ImageLayout::eShaderReadOnlyOptimal,
			vk::ImageLayout::eTransferSrcOptimal, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image, range
		};
		const auto toRead = vk::ImageMemoryBarrier {
			vk::AccessFlagBits::eTransferRead, vk::AccessFlagBits::eShaderRead, vk::ImageLayout::eTransferSrcOptimal,
			vk::ImageLayout::eShaderReadOnlyOptimal, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, image, range
		};
		cmd.vkCommandBuffer().pipelineBarrier(
			vk::PipelineStageFlagBits::eAllCommands, vk::PipelineStageFlagBits::eTransfer, vk::DependencyFlags(), 0uL, nullptr, 0uL, nullptr, 1uL, &toSrc
		);
		const auto region = vk::BufferImageCopy {
			0uLL, 0uL, 0uL, vk::ImageSubresourceLayers { vk::ImageAspectFlagBits::eColor, 0uL, 0uL, 1uL },
			vk::Offset3D { 0L, 0L, 0L }, vk::Extent3D { granularity.x, granularity.y, 1uL }
		};
		cmd.vkCommandBuffer().copyImageToBuffer(image, vk::ImageLayout::eTransferSrcOptimal, vk::Buffer { out.buffer.buffer }, 1uL, &region);
		cmd.vkCommandBuffer().pipelineBarrier(
			vk::PipelineStageFlagBits::eTransfer, vk::PipelineStageFlagBits::eAllCommands, vk::DependencyFlags(), 0uL, nullptr, 0uL, nullptr, 1uL, &toRead
		);
		cmd.end();
		cmd.submitWait();
		device()->graphicsQueue()->vkQueue().waitIdle();
		cmd.release();
		pool.destroy();

		return std::vector<u32> { out.words().begin(), out.words().end() };
	};

	/* Loads one page through the cache controller; the controller records the page, so a repeat would be a no-op */
	std::ignore = _cacheCtrl->markLoadedAsUsed(clone(resource), page(0uL));
	device()->vkDevice().waitIdle();
	const auto alone = readTexel();
	EXPECT_NE(alone, std::vector<u32>(alone.size(), 0uL)) << "page A did not stream any data";

	std::ignore = _cacheCtrl->markLoadedAsUsed(clone(resource), page(1uL));
	device()->vkDevice().waitIdle();
	const auto afterB = readTexel();

	EXPECT_EQ(afterB, alone);
	EXPECT_TRUE(validation().messages().empty());
}

namespace {
	std::atomic<hg::u32> teardownRuns { 0uL };

	// Checks after the fixture's teardown (destroyHeadless) that the retired item ran exactly once.
	class EditorSceneTeardown : public EditorSceneBoot {
	protected:
		void TearDown() override {
			EditorSceneBoot::TearDown();
			EXPECT_EQ(teardownRuns.load(), 1uL) << "retired item did not run exactly once during teardown";
		}
	};
}

// Teardown drains retired GPU data while the factories and the device are still alive.
TEST_F(EditorSceneTeardown, DrainsRetireQueue) {
	using namespace hg::engine;

	teardownRuns.store(0uL);

	graphics::TextureFactory* factory = graphics::TextureFactory::get();
	ASSERT_NE(factory, nullptr);

	device()->graphicsQueue()->retire()->defer(
		[]() {
			EXPECT_NE(graphics::TextureFactory::get(), nullptr) << "retired item ran after the factories went";
			teardownRuns.fetch_add(1uL);
		}
	);
}

// A GPU-carrying resource publishes staged values at extract and retires the old one after its tag completed.
namespace {
	std::atomic<u32> cowFreed { 0u };

	void countFree(ptr<int> value_) {
		delete value_;
		++cowFreed;
	}
}

TEST_F(EditorSceneBoot, CowResourcesPublishAtExtract) {
	using namespace hg::engine;

	auto* const queue = device()->graphicsQueue();
	cowFreed = 0u;

	auto* const first = new int { 1 };
	auto* const next = new int { 2 };
	auto* const cow = new resource::CopyOnWriteResource<int> { queue->retire(), first, &countFree };

	cow->stage(next);
	EXPECT_EQ(cow->peek(), first);

	queue->extract();
	EXPECT_EQ(cow->peek(), next);

	for (auto i = 0; i < 8 && cowFreed < 1u; ++i) {
		device()->vkDevice().waitIdle();
		queue->extract();
	}
	EXPECT_EQ(cowFreed.load(), 1u) << "the replaced value was not freed exactly once";

	delete cow;
	for (auto i = 0; i < 8 && cowFreed < 2u; ++i) {
		device()->vkDevice().waitIdle();
		queue->extract();
	}
	EXPECT_EQ(cowFreed.load(), 2u);
}
