#include "../pch.h"

/**/

#include <Engine.Graphics/vkinc.hpp>

#include "../Harness/GpuTest.hpp"

import Engine.Accel.Pipeline;
import Engine.Common;
import Engine.Graphics;
import Engine.Graphics.RenderGraph;
import Engine.Graphics.RenderGraph.Device;
import std;

using namespace hg::test::gpu;
using namespace hg::engine::render::graph;
using namespace hg;

namespace {
	struct NoBody {};

	/** Hands out tokens against a byte budget, so a test can force an allocation failure. */
	class FakeSource final :
		public BlockSource {
	public:
		u64 budget = ~0uLL;
		u64 live = 0uLL;
		u64 nextToken = 1uLL;
		std::vector<u64> freed;

		Opt<DeviceBlock> allocate(const u64 size_, u64, u32) override {
			if (live + size_ > budget) {
				return None;
			}

			live += size_;
			return DeviceBlock { nextToken++, {}, size_ };
		}

		void free(DeviceBlock block_) override {
			live -= block_.size;
			freed.push_back(block_.token);
		}
	};

	GraphPolicy policy(const u64 delay_) {
		GraphPolicy result {};
		result.blockReleaseDelayFrames = delay_;
		result.transientReleaseDelayFrames = delay_;
		return result;
	}

	ImageDesc smallImage(const vk::Format format_) {
		return ImageDesc {
			.format = format_,
			.extent = ExtentRule { .mode = ExtentRule::Mode::eFixed, .fixed = math::uivec3 { 64, 64, 1 }, .scale = 1.F },
			.layers = 1,
			.mips = 1,
			.samples = vk::SampleCountFlagBits::e1,
			.clear = None
		};
	}

	constexpr TargetExtent target { math::uivec3 { 256, 256, 1 } };

	class ResourcePoolGpu :
		public GpuTest {};
}

TEST(ResourcePool, BlockReusedWithinDelay) {
	FakeSource source {};
	ResourcePool pool { source, policy(4) };

	const auto first = pool.acquireBlock(1000, 256, 1u);
	ASSERT_TRUE(first.has_value());
	pool.release(*first);
	for (u64 frame = 1; frame < 4; ++frame) {
		pool.tick(frame);
	}

	const auto second = pool.acquireBlock(900, 256, 1u);
	ASSERT_TRUE(second.has_value());
	EXPECT_EQ(second->block.token, first->block.token);
	EXPECT_EQ(pool.blockCount(), 1uz);
	pool.release(*second);
}

TEST(ResourcePool, BlockReleasedAfterDelay) {
	FakeSource source {};
	const auto delay = policy(4);
	ResourcePool pool { source, delay };

	const auto first = pool.acquireBlock(1000, 256, 1u);
	ASSERT_TRUE(first.has_value());
	pool.release(*first);
	for (u64 frame = 1; frame <= delay.transientReleaseDelayFrames + 1; ++frame) {
		pool.tick(frame);
	}

	EXPECT_EQ(pool.blockCount(), 0uz);
	EXPECT_EQ(source.freed.size(), 1uz);
}

TEST(ResourcePool, EvictionPrefersSwitchedOffBranches) {
	FakeSource source {};
	source.budget = 4096uLL;
	ResourcePool pool { source, policy(240) };

	const auto kept = pool.acquireBlock(1024, 256, 1u);
	const auto plain = pool.acquireBlock(1024, 256, 1u);
	const auto offOlder = pool.acquireBlock(1024, 256, 1u);
	const auto offNewer = pool.acquireBlock(1024, 256, 1u);
	ASSERT_TRUE(kept && plain && offOlder && offNewer);
	pool.tick(1);
	pool.release(*kept);
	pool.release(*plain);
	pool.tick(2);
	pool.release(*offOlder, true);
	pool.tick(3);
	pool.release(*offNewer, true);

	// Another memory type: no reuse, and the budget is spent, so the pool must evict.
	const auto fresh = pool.acquireBlock(1024, 256, 2u);
	ASSERT_TRUE(fresh.has_value());
	ASSERT_EQ(source.freed.size(), 1uz);
	EXPECT_EQ(source.freed.front(), offOlder->block.token);
	pool.release(*fresh);
}

TEST(ResourcePool, ReuseRequiresAlignment) {
	FakeSource source {};
	ResourcePool pool { source, policy(4) };

	const auto first = pool.acquireBlock(1000, 256, 1u);
	ASSERT_TRUE(first.has_value());
	pool.release(*first);

	const auto second = pool.acquireBlock(1000, 4096, 1u);
	ASSERT_TRUE(second.has_value());
	EXPECT_NE(second->block.token, first->block.token);
	pool.release(*second);
}

TEST(ResourcePool, ReleaseFromAnotherThreadWhileTicking) {
	FakeSource source {};
	ResourcePool pool { source, policy(1'000'000) };

	constexpr auto count = 4096uz;
	auto blocks = Vector<HeapBlockRef> {};
	for (auto idx = 0uz; idx < count; ++idx) {
		const auto block = pool.acquireBlock(256, 256, 1u);
		ASSERT_TRUE(block.has_value());
		blocks.push_back(*block);
	}

	// a retire queue drain hands blocks back while the frame path ticks the pool
	std::atomic<bool> released { false };
	std::thread releaser {
		[&] {
			for (const auto& block : blocks) {
				pool.release(block);
			}
			released = true;
		}
	};
	for (auto frame = 1uLL; not released.load(); ++frame) {
		pool.tick(frame);
	}
	releaser.join();

	// every block was taken back, so all of them serve again without a new allocation
	auto again = Vector<HeapBlockRef> {};
	for (auto idx = 0uz; idx < count; ++idx) {
		const auto block = pool.acquireBlock(256, 256, 1u);
		ASSERT_TRUE(block.has_value());
		again.push_back(*block);
	}
	EXPECT_EQ(pool.blockCount(), count);
	EXPECT_EQ(source.nextToken, count + 1uLL);

	for (const auto& block : again) {
		pool.release(block);
	}
}

TEST_F(ResourcePoolGpu, HistoryReturnsPreviousFrame) {
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	PersistentStore store { device(), pool, [](StringView) { return 0uLL; } };
	const ResourceDesc desc = smallImage(vk::Format::eR8G8B8A8Unorm);

	const auto frame0 = store.history("taa", 7uLL, desc, target, 0uLL);
	ASSERT_TRUE(frame0.write != nullptr && frame0.read != nullptr);
	EXPECT_FALSE(frame0.readValid);
	const auto beforeMark = store.history("taa", 7uLL, desc, target, 1uLL);
	EXPECT_FALSE(beforeMark.readValid);
	store.markWritten(frame0.write); // the executor does this after the submit
	const auto frame1 = store.history("taa", 7uLL, desc, target, 1uLL);
	EXPECT_TRUE(frame1.readValid);

	EXPECT_EQ(frame1.read->serial, frame0.write->serial);
	EXPECT_EQ(frame1.write->serial, frame0.read->serial);
	EXPECT_NE(frame0.write->serial, frame0.read->serial);
}

TEST_F(ResourcePoolGpu, PersistentDeviceScopeIsShared) {
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	PersistentStore store { device(), pool, [](StringView) { return 0uLL; } };
	const ResourceDesc desc = smallImage(vk::Format::eR8G8B8A8Unorm);

	const auto left = store.acquire("lut", PersistentStore::deviceScope, desc, target);
	const auto right = store.acquire("lut", PersistentStore::deviceScope, desc, target);
	const auto view = store.acquire("lut", 5uLL, desc, target);
	ASSERT_TRUE(left != nullptr && view != nullptr);

	EXPECT_EQ(left, right);
	EXPECT_NE(left->serial, view->serial);
}

TEST_F(ResourcePoolGpu, DescriptionChangeAllocatesFreshPersistent) {
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	PersistentStore store { device(), pool, [](StringView) { return 0uLL; } };

	const ResourceDesc before = smallImage(vk::Format::eR8G8B8A8Unorm);
	const ResourceDesc after = smallImage(vk::Format::eR16G16B16A16Sfloat);

	const auto& live = *store.acquire("lut", PersistentStore::deviceScope, before, target);
	const auto serial = live.serial;
	const auto oldBlock = live.block;
	DeviceSizeQuery sizes { device(), [](StringView) { return 0uLL; } };
	const auto need = sizes.of(before, target);
	const auto changed = store.acquire("lut", PersistentStore::deviceScope, after, target);
	ASSERT_TRUE(changed != nullptr);
	// a device-scoped replacement waits for the caller to free it
	store.discard(store.takeReplaced());

	EXPECT_NE(changed->serial, serial);
	// The old block went back to the pool: a request of its class gets it again.
	const auto again = pool.acquireBlock(oldBlock.block.size, 1uLL, need.memoryTypeBits);
	ASSERT_TRUE(again.has_value());
	EXPECT_EQ(again->block.token, oldBlock.block.token);
	pool.release(*again);
	EXPECT_EQ(store.acquire("lut", PersistentStore::deviceScope, after, target), changed);
}

TEST_F(ResourcePoolGpu, SceneCountGrowthReallocatesWithoutRecompile) {
	Declaration decl {};
	BlockBuilder builder { decl };
	const auto buffer = builder.resource(
		"instances",
		BufferDesc {
			.size = SizeRule {
				.mode = SizeRule::Mode::eSceneCount,
				.bytes = 0uLL,
				.stride = 1024uLL,
				.countName = "instances",
				.capacity = 1024uLL,
				.growth = 2.F
			}
		},
		Lifetime::eTransient,
		Unwritten::eClear
	);
	builder.pass<NoBody>("fill").writes(buffer, Access::eStorageWrite);

	ExpandedGraph graph {};
	graph.declaration = decl;
	graph.live.assign(decl.passes.size(), true);
	auto spans = lifetimes(order(graph), graph);
	auto compiled = Arci<CompiledGraph>::create(
		GraphKey {}, std::move(graph), Vector<PassHandle> {}, std::move(spans), FrameBarriers {}, Vector<SwitchRange> {}, Vector<engine::accel::FixedState> {}
	);

	u64 count = 100uLL;
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	FrameState state { device(), pool, compiled, [&](StringView) { return count; }, target };
	ASSERT_TRUE(state.activate());
	ASSERT_TRUE(state.resource(buffer).has_value());

	const auto before = state.plan().placement.at(buffer).size;
	EXPECT_EQ(state.grow(buffer), FrameState::Growth::eFits);

	count = 3000uLL;
	EXPECT_EQ(state.grow(buffer), FrameState::Growth::eGrown);
	EXPECT_GT(state.plan().placement.at(buffer).size, before);
	EXPECT_TRUE(state.resource(buffer).has_value());
	EXPECT_EQ(state.compiled().get(), compiled.get());
	EXPECT_EQ(state.target().extent, target.extent);
}

TEST_F(ResourcePoolGpu, SubAllocatedBlocksBindAtTheirOffset) {
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	PersistentStore store { device(), pool, [](StringView) { return 0uLL; } };
	const ResourceDesc desc = BufferDesc { .size = SizeRule { .mode = SizeRule::Mode::eFixed, .bytes = 4096uLL, .stride = 1uLL, .countName = "", .capacity = 0uLL, .growth = 1.F } };

	// The pooled allocator doubles its memory objects (4096, 4096, 8192, 16384, ...), so six blocks force sharing.
	std::vector<const PersistentResource*> all {};
	for (const auto* name : { "a", "b", "c", "d", "e", "f" }) {
		const auto* res = store.acquire(name, PersistentStore::deviceScope, desc, target);
		ASSERT_NE(res, nullptr);
		all.push_back(res);
	}

	bool shared = false;
	bool nonZero = false;
	for (size_t i = 0; i < all.size(); ++i) {
		const auto& a = all[i]->block.block;
		EXPECT_EQ(all[i]->boundOffset, a.offset);
		nonZero |= a.offset != 0uLL;
		for (size_t j = i + 1; j < all.size(); ++j) {
			const auto& b = all[j]->block.block;
			if (a.memory != b.memory) {
				continue;
			}

			shared = true;
			EXPECT_TRUE(a.offset + a.size <= b.offset || b.offset + b.size <= a.offset);
		}
	}

	EXPECT_TRUE(shared);
	EXPECT_TRUE(nonZero);
}

TEST_F(ResourcePoolGpu, DepthAndMultisampleImagesCreate) {
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	PersistentStore store { device(), pool, [](StringView) { return 0uLL; } };

	auto msaa = smallImage(vk::Format::eR8G8B8A8Unorm);
	msaa.samples = vk::SampleCountFlagBits::e4;

	EXPECT_NE(store.acquire("depth", PersistentStore::deviceScope, smallImage(vk::Format::eD32Sfloat), target), nullptr);
	EXPECT_NE(store.acquire("msaa", PersistentStore::deviceScope, msaa, target), nullptr);
}

TEST_F(ResourcePoolGpu, TargetRelativePersistentReallocatesOnResize) {
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	PersistentStore store { device(), pool, [](StringView) { return 0uLL; } };

	auto relative = smallImage(vk::Format::eR8G8B8A8Unorm);
	relative.extent = ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = math::uivec3 { 0, 0, 0 }, .scale = 1.F };
	const ResourceDesc desc = relative;

	const auto scope = PersistentStore::targetScope(3uLL);
	const auto small = store.acquire("hdr", scope, desc, target);
	const auto serial = small->serial;
	const auto large = store.acquire("hdr", scope, desc, TargetExtent { math::uivec3 { 512, 512, 1 } });
	ASSERT_TRUE(large != nullptr);
	EXPECT_NE(large->serial, serial);
}

TEST_F(ResourcePoolGpu, TwoTargetsKeepTheirTargetRelativePersistents) {
	DeviceBlockSource source { device() };
	ResourcePool pool { source };
	PersistentStore store { device(), pool, [](StringView) { return 0uLL; } };

	auto relative = smallImage(vk::Format::eR8G8B8A8Unorm);
	relative.extent = ExtentRule { .mode = ExtentRule::Mode::eTargetRelative, .fixed = math::uivec3 { 0, 0, 0 }, .scale = 1.F };
	const ResourceDesc desc = relative;
	const TargetExtent wide { math::uivec3 { 512, 512, 1 } };

	EXPECT_THROW((void)store.acquire("hdr", PersistentStore::deviceScope, desc, target), std::logic_error);

	const auto first = PersistentStore::targetScope(1uLL);
	const auto second = PersistentStore::targetScope(2uLL);
	const auto left = store.acquire("hdr", first, desc, target);
	const auto right = store.acquire("hdr", second, desc, wide);
	ASSERT_TRUE(left != nullptr && right != nullptr);

	// alternating frames keep both
	EXPECT_EQ(store.acquire("hdr", first, desc, target), left);
	EXPECT_EQ(store.acquire("hdr", second, desc, wide), right);

	// resizing one target replaces only its own entry
	const auto leftSerial = left->serial;
	const auto resized = store.acquire("hdr", first, desc, wide);
	EXPECT_NE(resized->serial, leftSerial);
	EXPECT_EQ(store.acquire("hdr", second, desc, wide), right);

	store.releaseTarget(1uLL);
	EXPECT_EQ(store.acquire("hdr", second, desc, wide), right);
}
