#include "pch.h"

/**/

#include "CaptureGuard.hpp"

import Engine.Common;
import Engine.Memory;
import Engine.Observability;
import std;

using namespace hg::engine::obs;
using namespace hg;

namespace hg::test {
	namespace {
		struct AudioProbeDomain {
			static constexpr auto tag = engine::memory::Tag::eAudio;
		};
	}

	TEST(MemoryCounters, FrameMarkerPublishesTagStats) {
		const CaptureGuard guard { 0u };
		ASSERT_TRUE(startCapture().has_value());

		engine::memory::PagePool pool { engine::memory::Tag::eRender };
		const auto a = pool.acquire();
		const auto b = pool.acquire();
		engine::memory::PagePool audioPool { engine::memory::Tag::eAudio };
		const auto c = audioPool.acquire();
		// One finished arena cycle, so that the audio rows carry values
		{
			engine::memory::Arena<AudioProbeDomain> arena { audioPool };
			std::ignore = arena.core().allocate(64uz, 16uz);
		}
		audioPool.endCycle();
		const auto expected = engine::memory::snapshot(engine::memory::Tag::eRender);
		const auto audio = engine::memory::snapshot(engine::memory::Tag::eAudio);
		markFrame(1uLL);
		std::ignore = stopCapture();

		/* Release before any assertion: ~PagePool aborts with pages outstanding. */
		pool.release(a);
		pool.release(b);
		audioPool.release(c);

		EXPECT_GE(expected.heldBytes, 2uLL * engine::memory::PagePool::pageSize);

		EXPECT_GE(audio.heldBytes, engine::memory::PagePool::pageSize);

		const auto rows = std::array<std::pair<std::string_view, u64>, 18uz> {{
			{ "mem.render.heldBytes", expected.heldBytes },
			{ "mem.render.usedBytes", expected.usedBytes },
			{ "mem.render.lastCycleUsedBytes", expected.lastCycleUsedBytes },
			{ "mem.render.pages", expected.pages },
			{ "mem.render.upstreamAllocs", expected.upstreamAllocs },
			{ "mem.render.upstreamFrees", expected.upstreamFrees },
			{ "mem.render.arenaResets", expected.arenaResets },
			{ "mem.render.retainedBytes", expected.retainedBytes },
			{ "mem.render.inPageWasteBytes", expected.inPageWasteBytes },
			{ "mem.audio.heldBytes", audio.heldBytes },
			{ "mem.audio.usedBytes", audio.usedBytes },
			{ "mem.audio.lastCycleUsedBytes", audio.lastCycleUsedBytes },
			{ "mem.audio.pages", audio.pages },
			{ "mem.audio.upstreamAllocs", audio.upstreamAllocs },
			{ "mem.audio.upstreamFrees", audio.upstreamFrees },
			{ "mem.audio.arenaResets", audio.arenaResets },
			{ "mem.audio.retainedBytes", audio.retainedBytes },
			{ "mem.audio.inPageWasteBytes", audio.inPageWasteBytes }
		}};

		const auto records = CaptureGuard::drain();
		for (const auto& [name, value] : rows) {
			/* The gauge registers on its first set, so it is found by name in the metric list. */
			u64 id = 0uLL;
			for (const auto* m = firstMetric(); m != nullptr; m = m->next.load()) {
				if (std::string_view { m->name } == name) {
					id = m->id();
				}
			}
			ASSERT_NE(id, 0uLL) << name;

			u32 seen = 0u;
			for (const auto& [ring, record] : records) {
				if (record.kind == RecordKind::eCounter && record.id == id) {
					EXPECT_EQ(record.payload, value) << name;
					++seen;
				}
			}
			EXPECT_EQ(seen, 1u) << name;
		}
	}
}
