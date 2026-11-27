#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/GpuTest.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.Types;
import std;

using namespace hg::test::gpu;
using namespace hg::engine::graphics;
using namespace hg;

namespace {
	[[nodiscard]] SamplerDesc linearDesc() {
		auto desc = SamplerDesc {};
		desc.minFilter = vk::Filter::eLinear;
		desc.magFilter = vk::Filter::eLinear;
		desc.mipmapMode = vk::SamplerMipmapMode::eLinear;
		desc.addressU = vk::SamplerAddressMode::eClampToEdge;
		desc.addressV = vk::SamplerAddressMode::eClampToEdge;
		desc.addressW = vk::SamplerAddressMode::eClampToEdge;
		desc.maxLod = VK_LOD_CLAMP_NONE;
		return desc;
	}
}

TEST_F(GpuTest, SamplerCacheSameDescSameHandle) {
	const auto desc = linearDesc();
	const auto first = device()->sampler(desc);
	EXPECT_NE(first, nullptr);
	EXPECT_EQ(first, device()->sampler(desc));
}

TEST_F(GpuTest, SamplerCacheDifferentDescsDifferentHandles) {
	const auto a = linearDesc();
	auto b = linearDesc();
	b.minFilter = vk::Filter::eNearest;
	auto c = linearDesc();
	c.maxAnisotropy = 4.F;
	c.compare = vk::CompareOp::eLess;

	const auto ha = device()->sampler(a);
	const auto hb = device()->sampler(b);
	const auto hc = device()->sampler(c);
	EXPECT_NE(ha, hb);
	EXPECT_NE(ha, hc);
	EXPECT_NE(hb, hc);
}

TEST_F(GpuTest, SamplerCacheConcurrentSameDescOneHandle) {
	auto desc = linearDesc();
	desc.mipLodBias = 0.5F;

	constexpr auto count = 8uz;
	auto handles = std::array<VkSampler, count> {};
	auto threads = std::vector<std::thread> {};
	for (auto i = 0uz; i < count; ++i) {
		threads.emplace_back([&, i] { handles[i] = device()->sampler(desc); });
	}

	for (auto& thread : threads) {
		thread.join();
	}

	EXPECT_NE(handles[0], nullptr);
	for (const auto handle : handles) {
		EXPECT_EQ(handle, handles[0]);
	}
}

TEST_F(GpuTest, SamplerCacheAnisotropyExtremesAreValid) {
	auto high = linearDesc();
	high.maxAnisotropy = 1e6F;
	auto low = linearDesc();
	low.maxAnisotropy = 0.5F;

	EXPECT_NE(device()->sampler(high), nullptr);
	EXPECT_NE(device()->sampler(low), nullptr);
}
