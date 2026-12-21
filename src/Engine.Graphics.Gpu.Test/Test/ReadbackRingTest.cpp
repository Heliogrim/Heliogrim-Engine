#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/GpuTest.hpp"

import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;

using namespace hg;
using namespace hg::engine;

// The fixture shares its name with the ring type, so the graph namespace is not opened.
namespace rg = hg::engine::render::graph;
using rg::BufferDesc;
using rg::ExtentRule;
using rg::ImageDesc;
using rg::Range;
using rg::ResourceDesc;
using rg::ResourceView;
using rg::SceneCounts;
using rg::SizeRule;
using rg::TargetExtent;
using rg::readbackBytes;

namespace hg::test::gpu {
	namespace {
		class ReadbackRing :
			public GpuTest {};

		[[nodiscard]] ImageDesc imageOf(const vk::Format format_) {
			return ImageDesc {
				format_,
				ExtentRule { ExtentRule::Mode::eFixed, math::uivec3 { 64uL, 64uL, 1uL }, 1.F },
				1u,
				2u,
				vk::SampleCountFlagBits::e1,
				None,
				false
			};
		}

		[[nodiscard]] SizeRule fixedSize(const u64 bytes_) {
			return SizeRule { SizeRule::Mode::eFixed, bytes_, 0uLL, {}, 0uLL, 1.F };
		}
	}

	TEST_F(ReadbackRing, ClaimsEachSlotOnceThenIsFull) {

		rg::ReadbackRing ring { device(), String { "counters" }, 64uLL, 2u };

		const auto first = ring.claim(0uLL);
		const auto second = ring.claim(1uLL);
		ASSERT_TRUE(first.has_value());
		ASSERT_TRUE(second.has_value());
		ASSERT_NE(*first, *second);
		ASSERT_FALSE(ring.claim(2uLL).has_value());

		ring.release(*first);
		const auto again = ring.claim(3uLL);
		ASSERT_TRUE(again.has_value());
		ASSERT_EQ(*again, *first);
		ASSERT_EQ(ring.frame(*again), 3uLL);
		ASSERT_EQ(ring.name(), "counters");
		ASSERT_EQ(ring.depth(), 2u);
		ASSERT_EQ(ring.read(*again).size(), 64uLL);

		ring.release(*again);
		ring.release(*second);
	}

	TEST_F(ReadbackRing, SizesSlotsFromTheCopiedAspect) {

		const auto target = TargetExtent { math::uivec3 { 800uL, 600uL, 1uL } };
		const SceneCounts counts = [](StringView) { return 3uLL; };
		const auto color = vk::ImageAspectFlagBits::eColor;
		const auto depth = vk::ImageAspectFlagBits::eDepth | vk::ImageAspectFlagBits::eStencil;
		const auto bytesOf = [&](ref<const ResourceDesc> desc_, ref<const ResourceView> view_) {
			return readbackBytes(desc_, view_, target, counts);
		};

		const auto whole0 = ResourceView { {}, Range { 0u, Range::remaining }, Range { 0u, 1u }, color };
		const auto mip1 = ResourceView { {}, Range { 1u, 1u }, Range { 0u, 1u }, color };
		const auto whole1 = ResourceView { {}, Range { 0u, Range::remaining }, Range { 0u, 1u }, depth };
		const auto depthOnly = ResourceView { {}, Range { 0u, Range::remaining }, Range { 0u, 1u }, vk::ImageAspectFlagBits::eDepth };
		const auto stencilOnly = ResourceView { {}, Range { 0u, Range::remaining }, Range { 0u, 1u }, vk::ImageAspectFlagBits::eStencil };

		ASSERT_EQ(bytesOf(imageOf(vk::Format::eR16G16B16A16Sfloat), whole0), 64uLL * 64uLL * 8uLL);
		ASSERT_EQ(bytesOf(imageOf(vk::Format::eR16G16B16A16Sfloat), mip1), 32uLL * 32uLL * 8uLL);
		ASSERT_EQ(bytesOf(imageOf(vk::Format::eD32Sfloat), whole1), 64uLL * 64uLL * 4uLL);
		ASSERT_EQ(bytesOf(imageOf(vk::Format::eD32SfloatS8Uint), whole1), 64uLL * 64uLL * 4uLL);
		ASSERT_EQ(bytesOf(imageOf(vk::Format::eD24UnormS8Uint), whole1), 64uLL * 64uLL * 4uLL);
		ASSERT_EQ(bytesOf(imageOf(vk::Format::eD16Unorm), depthOnly), 64uLL * 64uLL * 2uLL);
		ASSERT_EQ(bytesOf(imageOf(vk::Format::eD16UnormS8Uint), depthOnly), 64uLL * 64uLL * 2uLL);
		ASSERT_EQ(bytesOf(imageOf(vk::Format::eD24UnormS8Uint), stencilOnly), 64uLL * 64uLL * 1uLL);

		ASSERT_EQ(bytesOf(BufferDesc { fixedSize(60uLL) }, whole0), 60uLL);
		// A buffer copy must not exceed its source, so the size is not rounded.
		ASSERT_EQ(bytesOf(BufferDesc { fixedSize(61uLL) }, whole0), 61uLL);
		ASSERT_EQ(
			bytesOf(BufferDesc { SizeRule { SizeRule::Mode::eSceneCount, 0uLL, 16uLL, "items", 3uLL, 2.F } }, whole0),
			48uLL
		);
	}

	TEST_F(ReadbackRing, StressClaimReleaseAcrossThreads) {

		constexpr auto depth = 3u;
		constexpr auto claims = 20'000u;
		constexpr auto claimers = 2u;
		constexpr auto releasers = 3u;
		// A lost release leaves the ring full for good; this many consecutive full claims fails instead of hanging.
		constexpr auto stallBudget = 5'000'000u;

		rg::ReadbackRing ring { device(), String { "stress" }, 16uLL, depth };

		std::array<std::atomic<bool>, depth> held {};
		std::array<std::atomic<u32>, depth> claimed {};
		std::array<std::atomic<u32>, depth> released {};
		std::atomic<u32> doubleClaims = 0u;
		std::atomic<u32> next = 0u;
		std::atomic<bool> stalled = false;
		std::atomic<bool> done = false;
		concurrent::SpinMutex queueLock;
		std::deque<u32> queue;

		std::vector<std::thread> releaserThreads;
		for (auto i = 0u; i < releasers; ++i) {
			releaserThreads.emplace_back(
				[&]() {
					while (true) {
						Opt<u32> slot = None;
						bool drained = false;
						withLock(
							queueLock,
							[&]() {
								if (not queue.empty()) {
									slot = queue.front();
									queue.pop_front();
								} else {
									drained = done.load();
								}
							}
						);

						if (slot.has_value()) {
							held[*slot].store(false);
							++released[*slot];
							ring.release(*slot);
						} else if (drained) {
							return;
						} else {
							std::this_thread::yield();
						}
					}
				}
			);
		}

		std::vector<std::thread> claimerThreads;
		for (auto i = 0u; i < claimers; ++i) {
			claimerThreads.emplace_back(
				[&]() {
					while (not stalled.load()) {
						const auto ticket = next.fetch_add(1u);
						if (ticket >= claims) {
							return;
						}

						Opt<u32> slot = ring.claim(ticket);
						for (auto stall = 0u; not slot.has_value(); ++stall) {
							if (stall >= stallBudget) {
								stalled.store(true);
								return;
							}
							std::this_thread::yield();
							slot = ring.claim(ticket);
						}

						if (held[*slot].exchange(true)) {
							++doubleClaims;
						}
						++claimed[*slot];
						withLock(queueLock, [&]() { queue.push_back(*slot); });
					}
				}
			);
		}

		for (auto& thread : claimerThreads) {
			thread.join();
		}
		done.store(true);
		for (auto& thread : releaserThreads) {
			thread.join();
		}

		ASSERT_FALSE(stalled.load());
		ASSERT_EQ(doubleClaims.load(), 0u);
		for (auto i = 0u; i < depth; ++i) {
			ASSERT_EQ(claimed[i].load(), released[i].load());
		}

		// Every slot came back: exactly `depth` claims succeed, then the ring is full.
		for (auto i = 0u; i < depth; ++i) {
			ASSERT_TRUE(ring.claim(0uLL).has_value());
		}
		ASSERT_FALSE(ring.claim(0uLL).has_value());
	}
}
