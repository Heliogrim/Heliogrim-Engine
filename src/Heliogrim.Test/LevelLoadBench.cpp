#include "pch.h"

/**/

#include <cstdio>

#include "PostResolveTypes.hpp"

import Engine.ACS;
import Engine.Common;
import Engine.Diagnostics;
import Engine.Level;
import Engine.Resource.Archive;
import Engine.Serialization;
import Engine.Serialization.Structures;
import std;

using namespace hg;
using namespace hg::engine::acs;
using namespace hg::engine::resource;

namespace ser = hg::engine::serialization;

/*
 * Disabled by default; run with `--gtest_also_run_disabled_tests --gtest_filter=LevelLoadBench.*`.
 * Only meaningful on an optimized build; compare runs of one machine. Medians, in nanoseconds per actor:
 * a column which stays flat from 1k to 16k actors scales linearly, one which grows with the count does not.
 *	load: whole `loadLevel`, every actor referencing the next one
 *	walk: only visiting each actor record of the archive, no actor is created
 *	resolve: only `resolvePending`, one reference per actor
 */
namespace hg::test {
	using namespace HeliogrimApi;

	namespace {
		/* Median nanoseconds of `run_`; `prepare_` runs untimed before each repetition. */
		[[nodiscard]] double medianNanos(const u32 repetitions_, const auto& prepare_, const auto& run_);

		[[nodiscard]] BindResult bindTarget(ref<Actor> owner_, u32, u32, ref<const ResolvedTarget> target_);

		void runBench(const u32 count_, const u32 repetitions_);
	}

	TEST(LevelLoadBench, DISABLED_Actors1k) {
		runBench(1'000u, 7u);
	}

	TEST(LevelLoadBench, DISABLED_Actors4k) {
		runBench(4'000u, 5u);
	}

	TEST(LevelLoadBench, DISABLED_Actors16k) {
		runBench(16'000u, 3u);
	}

	/**/

	namespace {
		double medianNanos(const u32 repetitions_, const auto& prepare_, const auto& run_) {
			Vector<double> samples {};
			for (u32 i = 0u; i < repetitions_; ++i) {
				prepare_();

				const auto start = std::chrono::steady_clock::now();
				run_();
				const auto stop = std::chrono::steady_clock::now();
				samples.push_back(std::chrono::duration<double, std::nano>(stop - start).count());
			}

			std::ranges::sort(samples);
			return samples[samples.size() / 2uz];
		}

		BindResult bindTarget(ref<Actor> owner_, u32, u32, ref<const ResolvedTarget> target_) {
			return bind_ref(static_cast<ref<RefHolderActor>>(owner_).target, target_);
		}

		void runBench(const u32 count_, const u32 repetitions_) {
			const auto engine = make_uptr<test_engine::SpawnEngine>();
			registerPostResolveSchemes(*engine);

			Vector<ActorGuid> guids {};
			for (u32 i = 0u; i < count_; ++i) {
				guids.push_back(generate_actor_guid());
			}

			BufferArchive archive {};
			writeLevel(
				archive,
				[&](auto& actors_) {
					for (size_t i = 0uz; i < guids.size(); ++i) {
						auto actor = actors_.addRecordSlot().intoStruct();
						writeRefHolder(actor, guids[i], guids[(i + 1uz) % guids.size()], None);
					}
				}
			);

			::hg::engine::diag::CollectingSink sink {};
			auto level = Arci<::hg::engine::core::Level> {};
			const auto load = medianNanos(
				repetitions_,
				[&] { level.reset(); },
				[&] { level = loadExpectingSuccess(archive, sink); }
			);
			ASSERT_EQ(level->getActors().size(), guids.size());
			ASSERT_EQ(codes(sink, "unresolved-reference"), 0uz);

			s64 visited = 0LL;
			const auto walk = medianNanos(
				repetitions_,
				[&] {
					archive.seek(0);
					visited = 0LL;
				},
				[&] {
					const auto structured = ser::StructuredArchive { archive };
					const auto actors = structured.getRootSlot().asStruct().getRecordSlot(ser::Symbols::Components).asSeq();
					const auto records = actors.getRecordCount();
					for (s64 i = 0LL; i < records; ++i) {
						visited += actors.getRecordSlot(static_cast<u64>(i)).slot() != nullptr ? 1LL : 0LL;
					}
				}
			);
			ASSERT_EQ(visited, static_cast<s64>(count_));

			Vector<ptr<Actor>> homed {};
			PendingRefs pending {};
			for (const auto actor : level->getActors()) {
				pending.setOwner(static_cast<u32>(homed.size()));
				homed.push_back(actor);
				pending.push(
					actorHolder,
					0u,
					RefTarget { guids[homed.size() % guids.size()], {} },
					&bindTarget,
					"target",
					Actor::typeId
				);
			}

			size_t unresolved = 0uz;
			const auto resolve = medianNanos(
				repetitions_,
				[&] {
					for (auto* const actor : homed) {
						static_cast<ref<RefHolderActor>>(*actor).target = {};
					}
				},
				[&] { unresolved += resolvePending(homed, pending.entries()).size(); }
			);
			ASSERT_EQ(unresolved, 0uz);
			ASSERT_TRUE(static_cast<ref<RefHolderActor>>(*homed.back()).target.get().has_value());

			std::printf(
				"[bench] actors=%6u ns/actor: load %9.1f walk %9.1f resolve %7.1f | sizeof(PendingRef)=%zu\n",
				count_,
				load / count_,
				walk / count_,
				resolve / count_,
				sizeof(PendingRef)
			);
		}
	}
}
