#include <gtest/gtest.h>

/**/

import std;
import Engine.Common;
import Engine.Memory;

using namespace hg::engine::memory;
using namespace hg;

namespace HgMemory {
	namespace {
		struct Rig {
			PagePool pool { Tag::eRender };
			std::vector<ptr<PageHeader>> live;

			~Rig() {
				setOutstanding(0uz);
			}

			void setOutstanding(const std::size_t n_) {
				while (live.size() < n_) {
					live.push_back(pool.acquire());
				}
				while (live.size() > n_) {
					pool.release(live.back());
					live.pop_back();
				}
			}

			void cycle(const std::size_t n_) {
				setOutstanding(n_);
				pool.endCycle();
			}

			void spikeCycle(const std::size_t peak_, const std::size_t end_) {
				setOutstanding(peak_);
				setOutstanding(end_);
				pool.endCycle();
			}

			[[nodiscard]] u64 floorOf(const u64 out_) const {
				return std::max(pool.baselinePages(), out_);
			}
		};
	}

	TEST(PagePoolRetention, SteadyKeepsEverything) {
		Rig rig;
		const auto before = snapshot(Tag::eRender);
		for (auto i = 0; i < 50; ++i) {
			rig.cycle(4uz);
		}
		EXPECT_EQ(snapshot(Tag::eRender).upstreamFrees - before.upstreamFrees, 0uLL);
		EXPECT_EQ(rig.pool.heldPages(), 4uLL);
		EXPECT_EQ(rig.pool.baselinePages(), 4uLL);
	}

	TEST(PagePoolRetention, SpikeDecaysAfterGrace) {
		Rig rig;
		for (auto i = 0; i < 50; ++i) {
			rig.cycle(4uz);
		}
		rig.spikeCycle(40uz, 4uz);
		EXPECT_EQ(rig.pool.baselinePages(), 9uLL);
		EXPECT_EQ(rig.pool.heldPages(), 40uLL);

		for (auto i = 0; i < 3; ++i) {
			rig.cycle(4uz);
			EXPECT_EQ(rig.pool.heldPages(), 40uLL);
		}
		rig.cycle(4uz);
		EXPECT_EQ(rig.pool.baselinePages(), 7uLL);
		EXPECT_EQ(rig.pool.heldPages(), 31uLL);

		for (auto i = 0; i < 80; ++i) {
			const auto prev = rig.pool.heldPages();
			rig.cycle(4uz);
			if (prev > rig.floorOf(4uLL)) {
				EXPECT_LT(rig.pool.heldPages(), prev);
			}
		}
		EXPECT_EQ(rig.pool.heldPages(), 4uLL);
		EXPECT_EQ(rig.pool.baselinePages(), 4uLL);
	}

	TEST(PagePoolRetention, PlateauRaisesBaseline) {
		Rig rig;
		auto before = snapshot(Tag::eRender);
		for (auto i = 0; i < 40; ++i) {
			if (i == 10) {
				before = snapshot(Tag::eRender);
			}
			rig.cycle(20uz);
		}
		EXPECT_GE(rig.pool.baselinePages(), 19uLL);
		EXPECT_EQ(snapshot(Tag::eRender).upstreamFrees - before.upstreamFrees, 0uLL);
	}

	TEST(PagePoolRetention, DropReturnsGradually) {
		Rig rig;
		for (auto i = 0; i < 40; ++i) {
			rig.cycle(20uz);
		}
		for (auto i = 0; i < 60; ++i) {
			const auto prev = rig.pool.heldPages();
			rig.cycle(4uz);
			const auto held = rig.pool.heldPages();
			const auto base = rig.pool.baselinePages();
			const auto cap = prev > base ? static_cast<u64>(std::ceil(static_cast<double>(prev - base) * 0.25)) : 0uLL;
			EXPECT_LE(prev - held, std::max(cap, 1uLL));
			EXPECT_GE(held, rig.floorOf(4uLL));
		}
		EXPECT_EQ(rig.pool.heldPages(), rig.floorOf(4uLL));
		EXPECT_LT(rig.pool.heldPages(), 20uLL);
	}

	TEST(PagePoolRetention, ArenaPatternKeepsBaseline) {
		Rig rig;
		const auto before = snapshot(Tag::eRender);
		for (auto i = 0; i < 50; ++i) {
			rig.setOutstanding(4uz);
			rig.cycle(0uz);
		}
		EXPECT_EQ(snapshot(Tag::eRender).upstreamFrees - before.upstreamFrees, 0uLL);
		EXPECT_EQ(rig.pool.baselinePages(), 4uLL);
		EXPECT_EQ(rig.pool.heldPages(), 4uLL);
	}

	TEST(PagePoolRetention, SpikeServedFromFreeListRaisesBaseline) {
		Rig rig;
		for (auto i = 0; i < 50; ++i) {
			rig.cycle(4uz);
		}
		rig.spikeCycle(40uz, 4uz);
		const auto before = snapshot(Tag::eRender);
		auto prev = rig.pool.baselinePages();
		for (auto i = 0; i < 10; ++i) {
			rig.setOutstanding(20uz);
			rig.cycle(4uz);
			EXPECT_GE(rig.pool.baselinePages(), prev);
			prev = rig.pool.baselinePages();
		}
		EXPECT_EQ(snapshot(Tag::eRender).upstreamFrees - before.upstreamFrees, 0uLL);
		EXPECT_EQ(rig.pool.heldPages(), 40uLL);
	}

	TEST(PagePoolRetention, BurstHintSuspendsDecay) {
		Rig rig;
		for (auto i = 0; i < 50; ++i) {
			rig.cycle(4uz);
		}
		rig.pool.expectBurst();
		rig.spikeCycle(40uz, 4uz);
		for (auto i = 0; i < 20; ++i) {
			rig.cycle(4uz);
			EXPECT_EQ(rig.pool.heldPages(), 40uLL);
		}
		rig.pool.settled();
		const auto held = rig.pool.heldPages();
		EXPECT_EQ(held, rig.floorOf(4uLL));
	}

	TEST(PagePoolRetention, TrimToBaselineFreesAllAbove) {
		Rig rig;
		rig.pool.expectBurst();
		for (auto i = 0; i < 50; ++i) {
			rig.cycle(4uz);
		}
		rig.spikeCycle(40uz, 4uz);
		for (auto i = 0; i < 100; ++i) {
			rig.cycle(4uz);
		}
		EXPECT_EQ(rig.pool.heldPages(), 40uLL);
		EXPECT_EQ(rig.pool.baselinePages(), 4uLL);

		rig.pool.trimToBaseline();
		EXPECT_EQ(rig.pool.heldPages(), 4uLL);
	}

	TEST(PagePoolRetention, PagesUsableAfterTrim) {
		Rig rig;
		for (auto i = 0; i < 50; ++i) {
			rig.cycle(4uz);
		}
		rig.spikeCycle(40uz, 4uz);
		rig.pool.expectBurst();
		rig.pool.settled();
		const auto held = rig.pool.heldPages();
		EXPECT_EQ(held, rig.floorOf(4uLL));
		const auto before = snapshot(Tag::eRender);

		rig.setOutstanding(40uz);

		EXPECT_EQ(snapshot(Tag::eRender).upstreamAllocs - before.upstreamAllocs, 40uLL - held);
		EXPECT_EQ(rig.pool.outstandingPages(), 40uLL);
		const std::set<ptr<PageHeader>> distinct { rig.live.begin(), rig.live.end() };
		EXPECT_EQ(distinct.size(), 40uz);
		for (auto* page : rig.live) {
			EXPECT_EQ(reinterpret_cast<std::uintptr_t>(page) % PagePool::pageSize, 0uLL);
		}
	}
}
