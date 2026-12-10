#include "pch.h"

/**/

#include <Engine.Graphics.Render.Command/Memory/RenderMemory.hpp>

import std;
import Engine.Common;
import Engine.Memory;

using namespace hg;
using namespace hg::engine::render;

namespace RenderMemory {
	TEST(RenderMemory, FrameOfSlotIsStable) {
		auto alloc = RenderAllocator {};
		EXPECT_EQ(&alloc.frame(0uL), &alloc.frame(0uL));
		EXPECT_NE(&alloc.frame(0uL), &alloc.frame(1uL));
	}

	TEST(RenderMemory, ReleaseOfUnknownSlotIsNoop) {
		auto alloc = RenderAllocator {};
		auto* kept = &alloc.frame(0uL);
		alloc.release(7uL);
		EXPECT_EQ(&alloc.frame(0uL), kept);
	}

	TEST(RenderMemory, DomainAllocateLivesUntilDestruction) {
		const auto before = engine::memory::snapshot(engine::memory::Tag::eRender);
		{
			auto alloc = RenderAllocator {};
			auto* a = alloc.allocate(64uz, 16uz);
			auto* b = alloc.allocate(64uz, 16uz);
			EXPECT_EQ(reinterpret_cast<std::uintptr_t>(a) % 16uz, 0uz);
			EXPECT_EQ(reinterpret_cast<std::uintptr_t>(b) % 16uz, 0uz);
			EXPECT_NE(a, b);
			std::memset(a, 0xAB, 64uz);
			alloc.frame(0uL).reset();
			EXPECT_EQ(static_cast<u8*>(a)[63], 0xAB);
		}
		const auto after = engine::memory::snapshot(engine::memory::Tag::eRender);
		EXPECT_EQ(after.heldBytes - before.heldBytes, 0uLL);
	}

	TEST(RenderMemory, FrameArenaTagsRender) {
		auto alloc = RenderAllocator {};
		const auto before = engine::memory::snapshot(engine::memory::Tag::eRender);
		auto bump = RecordingBump { alloc.frame(0uL) };
		EXPECT_NE(bump.allocate(32uz, 8uz), nullptr);
		EXPECT_EQ(engine::memory::snapshot(engine::memory::Tag::eRender).pages - before.pages, 1uLL);
	}

	TEST(RenderMemory, SecondFrameNeedsNoUpstream) {
		auto alloc = RenderAllocator {};
		const auto frameOnce = [&] {
			{
				auto bump = RecordingBump { alloc.frame(0uL) };
				for (auto i = 0uz; i < 3uz; ++i) {
					EXPECT_NE(bump.allocate(engine::memory::PagePool::payload - 64uz, 1uz), nullptr);
				}
			}
			alloc.frame(0uL).reset();
			alloc.endFrame();
		};
		frameOnce();
		const auto before = engine::memory::snapshot(engine::memory::Tag::eRender);
		frameOnce();
		EXPECT_EQ(engine::memory::snapshot(engine::memory::Tag::eRender).upstreamAllocs - before.upstreamAllocs, 0uLL);
	}
}
