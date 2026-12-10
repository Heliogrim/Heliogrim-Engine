#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/GpuTest.hpp"

import Engine.Common;
import Engine.Driver.Vulkan;
import Engine.Graphics;
import std;

using namespace hg::test::gpu;
using namespace hg::driver::vk;
using namespace hg;

namespace {
	class DescriptorArenaGpu :
		public GpuTest {
	protected:
		[[nodiscard]] ::vk::DescriptorSetLayout makeLayout(
			std::span<const ::vk::DescriptorSetLayoutBinding> bindings_
		) const {
			return device()->vkDevice().createDescriptorSetLayout({ {}, bindings_ });
		}
	};
}

TEST_F(DescriptorArenaGpu, GrowsPastFirstPool) {
	const auto vkDevice = device()->vkDevice();
	const auto binding = ::vk::DescriptorSetLayoutBinding {
		0uL, ::vk::DescriptorType::eUniformBuffer, 1uL, ::vk::ShaderStageFlagBits::eAll
	};
	const VkDescriptorSetLayout layout = makeLayout(std::span { &binding, 1uz });

	{
		VkDescriptorArena arena { vkDevice };
		EXPECT_EQ(arena.poolCount(), 1uz);
		EXPECT_EQ(arena.poolCreateFlags(), 0uL);

		const std::vector<VkDescriptorSetLayout> layouts(200uz, layout);
		std::vector<VkDescriptorSet> sets(200uz);
		arena.allocate(layouts, sets);
		EXPECT_GT(arena.poolCount(), 1uz);
		EXPECT_EQ(arena.poolCreateFlags(), 0uL);
		for (const auto set : sets) {
			EXPECT_NE(set, nullptr);
		}
	}

	vkDevice.destroyDescriptorSetLayout(layout);
}

TEST_F(DescriptorArenaGpu, ResetReusesPools) {
	const auto vkDevice = device()->vkDevice();
	const auto binding = ::vk::DescriptorSetLayoutBinding {
		0uL, ::vk::DescriptorType::eUniformBuffer, 1uL, ::vk::ShaderStageFlagBits::eAll
	};
	const VkDescriptorSetLayout layout = makeLayout(std::span { &binding, 1uz });

	{
		VkDescriptorArena arena { vkDevice };
		const std::vector<VkDescriptorSetLayout> layouts(200uz, layout);
		std::vector<VkDescriptorSet> sets(200uz);

		arena.allocate(layouts, sets);
		const auto pools = arena.poolCount();
		EXPECT_GT(pools, 1uz);

		arena.reset();
		arena.allocate(layouts, sets);
		EXPECT_EQ(arena.poolCount(), pools);

		// A larger request after reset skips the small kept pools and still fits one new pool.
		arena.reset();
		const std::vector<VkDescriptorSetLayout> bigLayouts(1000uz, layout);
		std::vector<VkDescriptorSet> bigSets(1000uz);
		arena.allocate(bigLayouts, bigSets);
		EXPECT_EQ(arena.poolCount(), pools + 1uz);
	}

	vkDevice.destroyDescriptorSetLayout(layout);
}

TEST_F(DescriptorArenaGpu, UploadArenaAlignsAndRewinds) {
	VkUploadArena arena { device()->vkPhysicalDevice(), device()->vkDevice() };
	const auto minAlign = device()->vkPhysicalDevice().getProperties().limits.minUniformBufferOffsetAlignment;

	const auto a = arena.allocate(10uLL, 1uLL);
	const auto b = arena.allocate(100uLL, 64uLL);
	const auto c = arena.allocate(8uLL, 1uLL);
	for (const auto& s : { a, b, c }) {
		EXPECT_EQ(s.offset % minAlign, 0uLL);
		EXPECT_NE(s.mapped, nullptr);
	}

	EXPECT_EQ(b.offset % 64uLL, 0uLL);
	EXPECT_EQ(a.buffer, b.buffer);
	EXPECT_GE(b.offset, a.offset + 10uLL);
	EXPECT_GE(c.offset, b.offset + 100uLL);

	// A request over the chunk size gets its own chunk.
	const auto big = arena.allocate(128uLL * 1024uLL, 16uLL);
	EXPECT_NE(big.buffer, a.buffer);

	arena.reset();
	const auto again = arena.allocate(10uLL, 1uLL);
	EXPECT_EQ(again.offset, 0uLL);
	EXPECT_EQ(again.buffer, a.buffer);
}

TEST_F(DescriptorArenaGpu, WriterFlushPassesValidation) {
	const auto vkDevice = device()->vkDevice();

	const std::array<::vk::DescriptorSetLayoutBinding, 3> bindings {
		::vk::DescriptorSetLayoutBinding { 0uL, ::vk::DescriptorType::eSampledImage, 1uL, ::vk::ShaderStageFlagBits::eAll },
		::vk::DescriptorSetLayoutBinding { 1uL, ::vk::DescriptorType::eSampler, 1uL, ::vk::ShaderStageFlagBits::eAll },
		::vk::DescriptorSetLayoutBinding { 2uL, ::vk::DescriptorType::eUniformBuffer, 1uL, ::vk::ShaderStageFlagBits::eAll },
	};
	const VkDescriptorSetLayout layout = makeLayout(bindings);

	const auto image = vkDevice.createImage(
		::vk::ImageCreateInfo {
			{}, ::vk::ImageType::e2D, ::vk::Format::eR8G8B8A8Unorm, { 4uL, 4uL, 1uL }, 1uL, 1uL,
			::vk::SampleCountFlagBits::e1, ::vk::ImageTiling::eOptimal, ::vk::ImageUsageFlagBits::eSampled,
			::vk::SharingMode::eExclusive
		}
	);
	const auto req = vkDevice.getImageMemoryRequirements(image);
	const auto props = device()->vkPhysicalDevice().getMemoryProperties();
	auto type = 0uL;
	while (type < props.memoryTypeCount && !(req.memoryTypeBits & (1uL << type))) {
		++type;
	}

	ASSERT_LT(type, props.memoryTypeCount);
	const auto memory = vkDevice.allocateMemory({ req.size, type });
	vkDevice.bindImageMemory(image, memory, 0uLL);
	const auto view = vkDevice.createImageView(
		::vk::ImageViewCreateInfo {
			{}, image, ::vk::ImageViewType::e2D, ::vk::Format::eR8G8B8A8Unorm, {},
			{ ::vk::ImageAspectFlagBits::eColor, 0uL, 1uL, 0uL, 1uL }
		}
	);
	const auto sampler = vkDevice.createSampler({});

	{
		VkUploadArena upload { device()->vkPhysicalDevice(), vkDevice };
		const auto slice = upload.allocate(64uLL, 16uLL);

		VkDescriptorArena arena { vkDevice };
		auto set = VkDescriptorSet {};
		arena.allocate(std::span { &layout, 1uz }, std::span { &set, 1uz });

		VkDescriptorWriter writer {};
		writer.image(set, 0uL, view, ::vk::ImageLayout::eShaderReadOnlyOptimal, ::vk::DescriptorType::eSampledImage);
		writer.sampler(set, 1uL, sampler);
		writer.buffer(set, 2uL, slice.buffer, slice.offset, 64uLL, ::vk::DescriptorType::eUniformBuffer);
		writer.flush(vkDevice);
	}

	vkDevice.destroySampler(sampler);
	vkDevice.destroyImageView(view);
	vkDevice.destroyImage(image);
	vkDevice.freeMemory(memory);
	vkDevice.destroyDescriptorSetLayout(layout);
}

TEST_F(DescriptorArenaGpu, WriterFlushesMoreThanEightDescriptors) {
	const auto vkDevice = device()->vkDevice();

	// 12: past the old inline capacity of 8, and the minimum per-stage uniform buffer limit
	constexpr auto count = 12uL;
	std::array<::vk::DescriptorSetLayoutBinding, count> bindings {};
	for (auto i = 0uL; i < count; ++i) {
		bindings[i] = ::vk::DescriptorSetLayoutBinding { i, ::vk::DescriptorType::eUniformBuffer, 1uL, ::vk::ShaderStageFlagBits::eCompute };
	}

	const VkDescriptorSetLayout layout = makeLayout(bindings);

	{
		VkUploadArena upload { device()->vkPhysicalDevice(), vkDevice };
		VkDescriptorArena arena { vkDevice };
		auto set = VkDescriptorSet {};
		arena.allocate(std::span { &layout, 1uz }, std::span { &set, 1uz });

		VkDescriptorWriter writer {};
		for (auto i = 0uL; i < count; ++i) {
			const auto slice = upload.allocate(16uLL * (i + 1uLL), 16uLL);
			writer.buffer(set, i, slice.buffer, slice.offset, 16uLL * (i + 1uLL), ::vk::DescriptorType::eUniformBuffer);
		}

		writer.flush(vkDevice);
	}

	vkDevice.destroyDescriptorSetLayout(layout);
	EXPECT_TRUE(validation().messages().empty());
}

TEST_F(DescriptorArenaGpu, WriterKeepsCapacityAcrossFlushes) {
	const auto vkDevice = device()->vkDevice();

	constexpr auto count = 10uL;
	std::array<::vk::DescriptorSetLayoutBinding, count> bindings {};
	for (auto i = 0uL; i < count; ++i) {
		bindings[i] = ::vk::DescriptorSetLayoutBinding { i, ::vk::DescriptorType::eUniformBuffer, 1uL, ::vk::ShaderStageFlagBits::eCompute };
	}

	const VkDescriptorSetLayout layout = makeLayout(bindings);

	{
		VkUploadArena upload { device()->vkPhysicalDevice(), vkDevice };
		VkDescriptorArena arena { vkDevice };
		auto set = VkDescriptorSet {};
		arena.allocate(std::span { &layout, 1uz }, std::span { &set, 1uz });

		VkDescriptorWriter writer {};
		const auto fill = [&] {
			for (auto i = 0uL; i < count; ++i) {
				const auto slice = upload.allocate(16uLL, 16uLL);
				writer.buffer(set, i, slice.buffer, slice.offset, 16uLL, ::vk::DescriptorType::eUniformBuffer);
			}
			writer.flush(vkDevice);
		};

		fill();
		const auto capacity = writer.capacityFingerprint();
		EXPECT_GE(capacity, 3uz * count);

		fill();
		EXPECT_EQ(writer.capacityFingerprint(), capacity);
	}

	vkDevice.destroyDescriptorSetLayout(layout);
	EXPECT_TRUE(validation().messages().empty());
}

TEST_F(DescriptorArenaGpu, DeviceLimitsMatchProperties) {
	EXPECT_EQ(
		device()->limits().maxUniformBufferRange,
		device()->vkPhysicalDevice().getProperties().limits.maxUniformBufferRange
	);
}

TEST_F(DescriptorArenaGpu, WriterDiscardDropsAbandonedEntries) {
	const auto vkDevice = device()->vkDevice();

	std::array<::vk::DescriptorSetLayoutBinding, 2> bindings {
		::vk::DescriptorSetLayoutBinding { 0uL, ::vk::DescriptorType::eUniformBuffer, 1uL, ::vk::ShaderStageFlagBits::eCompute },
		::vk::DescriptorSetLayoutBinding { 1uL, ::vk::DescriptorType::eUniformBuffer, 1uL, ::vk::ShaderStageFlagBits::eCompute },
	};
	const VkDescriptorSetLayout layout = makeLayout(bindings);

	{
		VkUploadArena upload { device()->vkPhysicalDevice(), vkDevice };
		VkDescriptorArena arena { vkDevice };
		auto stale = VkDescriptorSet {};
		arena.allocate(std::span { &layout, 1uz }, std::span { &stale, 1uz });

		VkDescriptorWriter writer {};
		const auto slice = upload.allocate(16uLL, 16uLL);
		writer.buffer(stale, 0uL, slice.buffer, slice.offset, 16uLL, ::vk::DescriptorType::eUniformBuffer);
		writer.buffer(stale, 1uL, slice.buffer, slice.offset, 16uLL, ::vk::DescriptorType::eUniformBuffer);

		// the recording threw before flush, and the retire reset the pool the staged set came from
		arena.reset();
		writer.discard();

		auto fresh = VkDescriptorSet {};
		arena.allocate(std::span { &layout, 1uz }, std::span { &fresh, 1uz });
		writer.buffer(fresh, 0uL, slice.buffer, slice.offset, 16uLL, ::vk::DescriptorType::eUniformBuffer);
		writer.buffer(fresh, 1uL, slice.buffer, slice.offset, 16uLL, ::vk::DescriptorType::eUniformBuffer);
		writer.flush(vkDevice);
	}

	vkDevice.destroyDescriptorSetLayout(layout);
	EXPECT_TRUE(validation().messages().empty());
}
