#include "pch.h"

/**/

#include "CaptureGuard.hpp"

import std;
import Engine.Common;
import Engine.Memory;
import Engine.Observability;

using namespace hg::engine::obs;
using namespace hg;

namespace hg::test {
	TEST(MemoryCounters, FrameMarkerPublishesRenderStats) {
		const CaptureGuard guard { 0u };
		ASSERT_TRUE(startCapture().has_value());

		engine::memory::PagePool pool { engine::memory::Tag::eRender };
		const auto a = pool.acquire();
		const auto b = pool.acquire();
		const auto expected = engine::memory::snapshot(engine::memory::Tag::eRender);
		markFrame(1uLL);
		std::ignore = stopCapture();

		/* Release before any assertion: ~PagePool aborts with pages outstanding. */
		pool.release(a);
		pool.release(b);

		EXPECT_GE(expected.heldBytes, 2uLL * engine::memory::PagePool::pageSize);

		const auto rows = std::array<std::pair<std::string_view, u64>, 9uz> {{
			{ "mem.render.heldBytes", expected.heldBytes },
			{ "mem.render.usedBytes", expected.usedBytes },
			{ "mem.render.lastCycleUsedBytes", expected.lastCycleUsedBytes },
			{ "mem.render.pages", expected.pages },
			{ "mem.render.upstreamAllocs", expected.upstreamAllocs },
			{ "mem.render.upstreamFrees", expected.upstreamFrees },
			{ "mem.render.arenaResets", expected.arenaResets },
			{ "mem.render.retainedBytes", expected.retainedBytes },
			{ "mem.render.inPageWasteBytes", expected.inPageWasteBytes }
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
