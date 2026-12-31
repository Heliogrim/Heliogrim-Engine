#include "pch.h"

/**/

#include <cstdio>
#include <Engine.ACS/Archetype/ArchetypeDefinition.inl.hpp>
#include <Engine.ACS/Archetype/ArchetypeLayout.inl.hpp>

#include "Timer.hpp"
#include "../Engine.Scheduler.Test/TestCompScheduler.hpp"
#include "../Heliogrim.Test/SpawnEngine.hpp"

import Engine.ACS;
import Engine.Async;
import Engine.Common;
import Engine.Core;
import Engine.Reflect;
import Engine.Scheduler;
import Engine.Serialization;
import std;

/**
 * Change numbers against reading every component, and what the numbers cost writers.
 *
 * DISABLED by default; run an optimized build with
 *	`--gtest_also_run_disabled_tests --gtest_filter=SceneChangeNumbersBenchmark.*`
 *
 * Readers run inside a task of the frame lane, as in the engine.
 * Every timed part starts with cold caches; CHANGEBENCH_WARM=1 keeps them warm.
 * CHANGEBENCH_ONLY=<index into `rates`> measures one change rate per process.
 * CHANGEBENCH_ACTORS=<1000 to 2000000> replaces the 100000 actors of the kinds tests; their rows then say `<kind>:<n>`.
 *
 * Rows: CHANGEBENCH,name,actors,percent,repeats,median us,min us,max us,ns per actor (visits, cells) or per write.
 * `close` rows: ns per domain. A close does the same work with or without writes before it.
 */
namespace HeliogrimApi {
	using namespace ::hg::engine::acs;
	using namespace ::hg;

	struct ChangeStub : InheritMeta<ChangeStub, HierarchyComponent> {
		using InheritMeta::InheritMeta;
		inline constexpr static ComponentTypeId typeId { "BenchChangeStub"_typeId };
		ChangeStub() = delete;

		u32 payload = 0u;
	};

	class ChangeMover :
		public InheritArchetype<ChangeMover, Actor> {
	public:
		using this_type = ChangeMover;
		inline constexpr static type_id typeId { "BenchChangeMover"_typeId };

		using layout = ActorLayout<Slot<"root", ChangeStub>>;

	public:
		explicit ChangeMover(ref<const ActorInitializer> initializer_) :
			InheritArchetype(initializer_) {}
	};

	class ChangePair :
		public InheritArchetype<ChangePair, Actor> {
	public:
		using this_type = ChangePair;
		inline constexpr static type_id typeId { "BenchChangePair"_typeId };

		using layout = ActorLayout<Slot<"root", ChangeStub, Children<Slot<"leaf", ChangeStub>>>>;

	public:
		explicit ChangePair(ref<const ActorInitializer> initializer_) :
			InheritArchetype(initializer_) {}
	};

	class ChangeFamily :
		public InheritArchetype<ChangeFamily, Actor> {
	public:
		using this_type = ChangeFamily;
		inline constexpr static type_id typeId { "BenchChangeFamily"_typeId };

		using layout = ActorLayout<Slot<"root", ChangeStub, Children<Slot<"leaf", ChangeStub, Count<2>>>>>;

	public:
		explicit ChangeFamily(ref<const ActorInitializer> initializer_) :
			InheritArchetype(initializer_) {}
	};

	/* Nine component types in nine archetypes. */

	inline constexpr std::array kindStubIds {
		"BenchKindStub0"_typeId,
		"BenchKindStub1"_typeId,
		"BenchKindStub2"_typeId,
		"BenchKindStub3"_typeId,
		"BenchKindStub4"_typeId,
		"BenchKindStub5"_typeId,
		"BenchKindStub6"_typeId,
		"BenchKindStub7"_typeId,
		"BenchKindStub8"_typeId
	};
	inline constexpr std::array kindActorIds {
		"BenchKindActor0"_typeId,
		"BenchKindActor1"_typeId,
		"BenchKindActor2"_typeId,
		"BenchKindActor3"_typeId,
		"BenchKindActor4"_typeId,
		"BenchKindActor5"_typeId,
		"BenchKindActor6"_typeId,
		"BenchKindActor7"_typeId,
		"BenchKindActor8"_typeId
	};

	template <u32 Index_>
	struct KindStub : InheritMeta<KindStub<Index_>, HierarchyComponent> {
		using InheritMeta<KindStub<Index_>, HierarchyComponent>::InheritMeta;
		inline constexpr static ComponentTypeId typeId { kindStubIds[Index_] };
		KindStub() = delete;

		u32 payload = 0u;
	};

	template <u32 Index_>
	class KindActor :
		public InheritArchetype<KindActor<Index_>, Actor> {
	public:
		using this_type = KindActor;
		inline constexpr static type_id typeId { kindActorIds[Index_] };

		using layout = ActorLayout<Slot<"root", KindStub<Index_>>>;

	public:
		explicit KindActor(ref<const ActorInitializer> initializer_) :
			InheritArchetype<KindActor<Index_>, Actor>(initializer_) {}
	};
}

template <hg::u32 Index_>
class hg::engine::serialization::access::Layout<HeliogrimApi::KindStub<Index_>> {
public:
	inline constexpr static std::array fields {
		HG_LAYOUT_RAW(HeliogrimApi::KindStub<Index_>, payload, ::hg::u32)
	};
};

template <hg::u32 Index_>
class hg::engine::serialization::access::Structure<HeliogrimApi::KindStub<Index_>> {
public:
	static void serialize(hg::ref<const HeliogrimApi::KindStub<Index_>>, hg::mref<StructScopedSlot>) {}

	static void hydrate(hg::ref<const StructScopedSlot>, hg::ref<HeliogrimApi::KindStub<Index_>>) {}
};

template <>
class hg::engine::serialization::access::Layout<HeliogrimApi::ChangeStub> {
public:
	inline constexpr static std::array fields {
		HG_LAYOUT_RAW(HeliogrimApi::ChangeStub, payload, ::hg::u32)
	};
};

/* Structured schemes are never used here; the archetype ops reference them. */
using namespace hg::engine::serialization;
using namespace hg::engine::acs;
using namespace hg;

template <>
void access::Structure<HeliogrimApi::ChangeStub>::serialize(ref<const HeliogrimApi::ChangeStub>, mref<StructScopedSlot>) {}

template <>
void access::Structure<HeliogrimApi::ChangeStub>::hydrate(ref<const StructScopedSlot>, ref<HeliogrimApi::ChangeStub>) {}

template class hg::InheritArchetype<HeliogrimApi::ChangeMover, hg::Actor>;

template class hg::InheritArchetype<HeliogrimApi::ChangePair, hg::Actor>;

template class hg::InheritArchetype<HeliogrimApi::ChangeFamily, hg::Actor>;

template class hg::InheritArchetype<HeliogrimApi::KindActor<0u>, hg::Actor>;

template class hg::InheritArchetype<HeliogrimApi::KindActor<1u>, hg::Actor>;

template class hg::InheritArchetype<HeliogrimApi::KindActor<2u>, hg::Actor>;

template class hg::InheritArchetype<HeliogrimApi::KindActor<3u>, hg::Actor>;

template class hg::InheritArchetype<HeliogrimApi::KindActor<4u>, hg::Actor>;

template class hg::InheritArchetype<HeliogrimApi::KindActor<5u>, hg::Actor>;

template class hg::InheritArchetype<HeliogrimApi::KindActor<6u>, hg::Actor>;

template class hg::InheritArchetype<HeliogrimApi::KindActor<7u>, hg::Actor>;

template class hg::InheritArchetype<HeliogrimApi::KindActor<8u>, hg::Actor>;

namespace Performance {
	namespace {
		constexpr u32 population = 100'000u;
		constexpr u32 repeats = 7u;
		constexpr u32 cellCount = 10u;
		constexpr u32 actorsPerCell = 1000u;
		constexpr u32 actorsPerDomain = 20u;
		constexpr u32 workerCount = 4u;
		constexpr u32 kindCount = 9u;
		// The reader of a third is registered for the first three kinds.
		constexpr u32 wantedKinds = 3u;
		constexpr size_t flushBytes = 256uLL << 20u;
		constexpr std::array rates { 0u, 1u, 2u, 5u, 10u, 20u, 30u, 50u, 75u, 90u, 100u };

		volatile f64 sink = 0.;

		struct Kind {
			std::string_view name;
			bool pooled;
			u32 componentsPerActor;
		};

		constexpr Kind archetype { "archetype", false, 1u };
		constexpr Kind pooled { "pooled", true, 1u };
		constexpr Kind archetypePair { "archetypePair", false, 2u };
		constexpr Kind pooledPair { "pooledPair", true, 2u };
		constexpr Kind archetypeFamily { "archetypeFamily", false, 3u };
		constexpr Kind pooledFamily { "pooledFamily", true, 3u };

		using Work = std::function<void()>;

		/** Which actors a rate changes; the last two also time closing the number. */
		enum class Pick {
			eShuffled,
			eNear,
			eSpread,
			eWholeDomains
		};

		struct Row {
			String name;
			Work work;
			size_t visits;
			Vector<f64> micros {};
		};

		/** Threads that wait outside of the timed part, so that a run costs no thread start. */
		class Workers {
		public:
			Workers();

			~Workers();

		private:
			std::barrier<> _begin { workerCount + 1 };
			std::barrier<> _end { workerCount + 1 };
			std::function<void(u32)> _work {};
			Vector<std::jthread> _threads {};

		public:
			void run(ref<const std::function<void(u32)>> work_);
		};

		class Clock {
		public:
			Clock();

		private:
			bool _warm;
			Vector<u8> _evict;

		public:
			/** @returns microseconds */
			[[nodiscard]] f64 time(ref<const Work> work_);
		};

		[[nodiscard]] Vector<ptr<Actor>> createCell(
			ref<Registry> registry_, ref<const Kind> kind_, const DomainId domain_, const u32 count_
		);

		void report(ref<const Kind> kind_, const u32 percent_, ref<Row> row_, const size_t per_);

		/** Runs `work_` in a task of the frame lane. @returns microseconds */
		[[nodiscard]] f64 timeInTask(ref<Clock> clock_, ref<const Work> work_);

		/** @param position_ position of the changed component in its actor */
		void measureRate(
			ref<Registry> registry_, ref<const Kind> kind_, ref<Clock> clock_,
			const std::span<const ptr<HierarchyComponent>> components_, const u32 percent_, const u32 position_,
			const Pick pick_ = Pick::eShuffled
		);

		/** The registry of an engine with a running scheduler. */
		void withRegistry(ref<const std::function<void(ref<Registry>)>> fn_);

		/** @returns the rates to measure, none for a bad CHANGEBENCH_ONLY */
		[[nodiscard]] std::span<const u32> chosenRates();

		[[nodiscard]] Vector<ptr<HierarchyComponent>> componentsOf(ref<const Vector<ptr<Actor>>> actors_);

		/** The kinds tests, with CHANGEBENCH_ACTORS applied. */
		void measurePopulation(ref<const Kind> kind_);

		void measure(ref<const Kind> kind_, const u32 actors_);

		void measureDomains(ref<const Kind> kind_, const u32 domains_);

		void measureKinds(ref<const Kind> kind_);

		void measureCells(ref<const Kind> kind_);
	}

	TEST(SceneChangeNumbersBenchmark, DISABLED_Archetype) {
		std::printf("CHANGESIZE,HierarchyComponent,%zu\n", sizeof(HierarchyComponent));
		std::printf("CHANGESIZE,Actor,%zu\n", sizeof(Actor));

		measurePopulation(archetype);
	}

	TEST(SceneChangeNumbersBenchmark, DISABLED_Pooled) {
		measurePopulation(pooled);
	}

	TEST(SceneChangeNumbersBenchmark, DISABLED_ArchetypePair) {
		measurePopulation(archetypePair);
	}

	TEST(SceneChangeNumbersBenchmark, DISABLED_PooledPair) {
		measurePopulation(pooledPair);
	}

	TEST(SceneChangeNumbersBenchmark, DISABLED_ArchetypeFamily) {
		measurePopulation(archetypeFamily);
	}

	TEST(SceneChangeNumbersBenchmark, DISABLED_PooledFamily) {
		measurePopulation(pooledFamily);
	}

	TEST(SceneChangeNumbersBenchmark, DISABLED_ArchetypeCells) {
		measureCells(archetype);
	}

	TEST(SceneChangeNumbersBenchmark, DISABLED_PooledCells) {
		measureCells(pooled);
	}

	TEST(SceneChangeNumbersBenchmark, DISABLED_ArchetypeFamilyCells) {
		measureCells(archetypeFamily);
	}

	TEST(SceneChangeNumbersBenchmark, DISABLED_PooledFamilyCells) {
		measureCells(pooledFamily);
	}

	TEST(SceneChangeNumbersBenchmark, DISABLED_SmallDomains) {
		measureDomains({ "domains1000", false, 1u }, 1000u);
		measureDomains({ "domains4000", false, 1u }, 4000u);
	}

	TEST(SceneChangeNumbersBenchmark, DISABLED_ThirdOfKinds) {
		measureKinds({ "nineKinds", false, 1u });
	}

	TEST(SceneChangeNumbersBenchmark, DISABLED_ManyComponents) {
		measure({ "manyComponents", true, 40u }, 3000u);
	}

	/**/

	namespace {
		Workers::Workers() {
			for (auto worker = 0u; worker < workerCount; ++worker) {
				_threads.emplace_back(
					[this, worker] {
						for (;;) {
							_begin.arrive_and_wait();
							if (not _work) {
								return;
							}

							_work(worker);
							_end.arrive_and_wait();
						}
					}
				);
			}
		}

		Workers::~Workers() {
			_work = {};
			_begin.arrive_and_wait();
		}

		void Workers::run(ref<const std::function<void(u32)>> work_) {
			_work = work_;
			_begin.arrive_and_wait();
			_end.arrive_and_wait();
		}

		Clock::Clock() :
			_warm(std::getenv("CHANGEBENCH_WARM") != nullptr),
			_evict(flushBytes) {}

		f64 Clock::time(ref<const Work> work_) {
			if (not _warm) {
				std::atomic<u64> sum { 0uLL };
				const auto flush = [this, &sum](const u16 index_, const u16 count_) noexcept {
					const auto lines = _evict.size() / 64uLL;
					u64 part = 0uLL;
					for (auto line = lines * index_ / count_; line < lines * (index_ + 1uLL) / count_; ++line) {
						part += ++_evict[line * 64uLL];
					}
					sum += part;
				};
				// One part per worker: reaches the shared cache and the own caches of the workers that take a part.
				if (auto scheduler = ::hg::engine::Scheduler::get(); scheduler.has_value()) {
					::hg::engine::scheduler::parallelFor(
						*scheduler,
						::hg::engine::scheduler::BatchCount::eAuto,
						flush,
						::hg::engine::scheduler::Lane::eFrame
					);

				} else {
					flush(0u, 1u);
				}
				sink = sink + static_cast<f64>(sum.load());
			}

			auto timer = Timer {};
			timer.begin();
			work_();
			timer.end();
			return static_cast<f64>(timer.nanos) / 1000.;
		}

		Vector<ptr<Actor>> createCell(
			ref<Registry> registry_, ref<const Kind> kind_, const DomainId domain_, const u32 count_
		) {
			if (not kind_.pooled) {
				switch (kind_.componentsPerActor) {
					case 1u: return registry_.createActors(&HeliogrimApi::ChangeMover::actorClass(), count_, domain_);
					case 2u: return registry_.createActors(&HeliogrimApi::ChangePair::actorClass(), count_, domain_);
					default: return registry_.createActors(&HeliogrimApi::ChangeFamily::actorClass(), count_, domain_);
				}
			}

			Vector<ptr<Actor>> actors {};
			actors.reserve(count_);
			for (auto index = 0u; index < count_; ++index) {
				auto* const actor = registry_.createActor(domain_, ActorInitializer { registry_ });
				auto& root = *actor->addComponent<HierarchyComponent>();
				for (auto child = 1u; child < kind_.componentsPerActor; ++child) {
					(void) actor->addComponent<HierarchyComponent>({ .parent = Some<ref<HierarchyComponent>>(root) });
				}
				actors.emplace_back(actor);
			}
			return actors;
		}

		void report(ref<const Kind> kind_, const u32 percent_, ref<Row> row_, const size_t per_) {
			std::ranges::sort(row_.micros);
			const auto median = row_.micros[row_.micros.size() / 2uLL];
			std::printf(
				"CHANGEBENCH,%s,%.*s,%u,%zu,%.1f,%.1f,%.1f,%.2f\n",
				row_.name.c_str(), static_cast<int>(kind_.name.size()), kind_.name.data(), percent_,
				row_.micros.size(), median, row_.micros.front(), row_.micros.back(),
				median * 1000. / static_cast<f64>(per_)
			);
		}

		f64 timeInTask(ref<Clock> clock_, ref<const Work> work_) {
			f64 micros = 0.;
			// Static: the task may still be in notify_one when the wait below has already returned.
			static std::atomic_flag done {};
			done.clear();
			// Resolved: a plain thread has no lane to hand down. The clock runs in the task, not around it.
			::hg::engine::Scheduler::get()->execResolved(
				::hg::engine::scheduler::task::make_task(
					[&] {
						micros = clock_.time(work_);
						done.test_and_set();
						done.notify_one();
					},
					::hg::engine::scheduler::Lane::eFrame
				)
			);
			done.wait(false);
			return micros;
		}

		void measureRate(
			ref<Registry> registry_, ref<const Kind> kind_, ref<Clock> clock_,
			const std::span<const ptr<HierarchyComponent>> components_, const u32 percent_, const u32 position_,
			const Pick pick_
		) {
			const auto actors = static_cast<u32>(components_.size() / kind_.componentsPerActor);
			const auto count = static_cast<u32>(u64 { actors } * percent_ / 100u);
			Vector<u32> indices(actors);
			std::iota(indices.begin(), indices.end(), 0u);
			if (pick_ == Pick::eShuffled) {
				std::ranges::shuffle(indices, std::mt19937 { 7u });
			}
			indices.resize(count);
			if (pick_ == Pick::eWholeDomains) {
				// The same actors, the `writeShuffled` row writes them out of order.
				std::ranges::shuffle(indices, std::mt19937 { 7u });
			}
			if (pick_ == Pick::eSpread) {
				// Every k-th actor over all domains.
				for (auto index = 0u; index < count; ++index) {
					indices[index] = static_cast<u32>(static_cast<u64>(index) * actors / count);
				}
				std::ranges::shuffle(indices, std::mt19937 { 7u });
			}

			const auto choose = [&] {
				Vector<ptr<HierarchyComponent>> chosen {};
				chosen.reserve(count);
				for (const auto index : indices) {
					chosen.emplace_back(components_[index * kind_.componentsPerActor + position_]);
				}
				return chosen;
			};
			const auto shuffled = choose();
			std::ranges::sort(indices);
			const auto chosen = choose();

			auto factor = static_cast<f32>(percent_ * 1000u + position_ * 500u) + 1.F;
			Transform next {};
			Vector<Transform> values(count);
			Workers workers {};

			/* Writers */

			const auto writeAll = [&](const std::span<const ptr<HierarchyComponent>> targets_) {
				for (auto* const component : targets_) {
					component->setLocalTransform(next);
				}
			};
			std::array writers {
				Row { "write", [&] { writeAll(chosen); }, 0uLL },
				Row { "writeBulk", [&] { HierarchyComponent::setLocalTransforms(chosen, values); }, 0uLL },
				Row { "writeShuffled", [&] { writeAll(shuffled); }, 0uLL },
				Row {
					"writeFour",
					[&] {
						workers.run(
							[&](const u32 worker_) {
								const auto from = count * worker_ / workerCount;
								const auto to = count * (worker_ + 1u) / workerCount;
								writeAll(std::span { chosen }.subspan(from, to - from));
							}
						);
					},
					0uLL
				},
				Row {
					"writeFourInterleaved",
					[&] {
						workers.run(
							[&](const u32 worker_) {
								for (auto index = worker_; index < count; index += workerCount) {
									chosen[index]->setLocalTransform(next);
								}
							}
						);
					},
					0uLL
				}
			};

			/* Readers */

			auto seen = registry_.changes().now();
			const auto all = registry_.addChangeReader(
				std::array {
					ChangeWish::of<HierarchyComponent>({ .transform = true, .value = true })
				}
			);
			// A cursor lives as long as its reader, so it keeps its lists over the passes. `x3` stands for three readers.
			std::array cursors { ChangeCursor { all }, ChangeCursor { all }, ChangeCursor { all } };
			const auto changed = [&](ref<ChangeCursor> cursor_, const auto& visit_) {
				// Several passes read since the same number.
				cursor_.debugReadUpTo(seen);
				registry_.forEachChanged(cursor_, visit_);
			};
			auto now = seen;
			auto total = 0.;
			size_t visited = 0uLL;
			const auto read = [&](ref<const HierarchyComponent> component_) {
				total += static_cast<f64>(component_.getLocalTransform().scale().x);
				++visited;
			};
			const auto forAll = [&](const auto& fn_) {
				/* Pooled components have no registry-wide walk, so a reader of all of them keeps a list. */
				if (kind_.pooled) {
					for (const auto* const component : components_) {
						fn_(*component);
					}
					return;
				}

				registry_.forEachSpan<HierarchyComponent>(
					[&](const ComponentSpan<HierarchyComponent> span_) {
						for (auto index = 0u; index < span_.count; ++index) {
							fn_(span_[index]);
						}
					}
				);
			};
			const auto readChanged = [&](ref<ChangeCursor> cursor_) {
				changed(cursor_, [&](ref<HierarchyComponent> component_, ChangeKinds) { read(component_); });
			};
			const auto scan = [&] {
				forAll(
					[&](ref<const HierarchyComponent> component_) {
						bool changed = isNewer(component_.valueChanged(), seen, now);
						for (const auto* at = &component_; at != nullptr && not changed; at = at->getParentComponent()) {
							changed = isNewer(at->transformChanged(), seen, now);
						}
						if (changed) {
							read(component_);
						}
					}
				);
			};
			const auto once = static_cast<size_t>(count) * (position_ == 0u ? kind_.componentsPerActor : 1u);
			std::array readers {
				Row {
					"identify",
					[&] {
						changed(cursors[0], [&](ref<HierarchyComponent>, ChangeKinds) { ++visited; });
					},
					once
				},
				Row { "identifyRead", [&] { readChanged(cursors[0]); }, once },
				Row {
					"x3 identifyRead",
					[&] {
						for (auto& cursor : cursors) {
							readChanged(cursor);
						}
					},
					3uLL * once
				},
				Row { "scanRead", scan, once },
				Row { "visitAll", [&] { forAll(read); }, components_.size() }
			};

			const auto closes = pick_ == Pick::eSpread || pick_ == Pick::eWholeDomains;
			Row close { "close", {}, 0uLL };
			const Work closeNumber = [&] { (void) registry_.closeChanges(); };

			/**/

			for (auto repeat = 0u; repeat <= repeats; ++repeat) {
				for (auto& writer : writers) {
					// A new value each time, an equal one records nothing.
					next = Transform({}, {}, math::vec3 { factor += 1.F });
					std::ranges::fill(values, next);
					seen = registry_.closeChanges();
					const auto micros = clock_.time(writer.work);
					if (repeat > 0u) {
						writer.micros.emplace_back(micros);
					}
				}
				now = registry_.changes().now();

				for (auto offset = 0uLL; offset < readers.size(); ++offset) {
					auto& reader = readers[(offset + repeat) % readers.size()];
					visited = 0uLL;
					const auto micros = timeInTask(clock_, reader.work);
					EXPECT_EQ(visited, reader.visits) << reader.name;
					if (repeat > 0u) {
						reader.micros.emplace_back(micros);
					}
				}
				sink = sink + total;

				if (closes) {
					next = Transform({}, {}, math::vec3 { factor += 1.F });
					(void) registry_.closeChanges();
					writeAll(chosen);
					const auto written = timeInTask(clock_, closeNumber);
					if (repeat > 0u) {
						close.micros.emplace_back(written);
					}
				}
			}

			const String prefix = pick_ == Pick::eSpread ? "spread " :
				pick_ != Pick::eShuffled ? "near " :
				kind_.componentsPerActor == 1u ? "" :
				position_ == 0u ? "root " :
				kind_.componentsPerActor > 3u ? "one " : "leaf ";
			for (auto& row : writers) {
				row.name = prefix + row.name;
				report(kind_, percent_, row, std::max(count, 1u));
			}
			for (auto& row : readers) {
				row.name = prefix + row.name;
				report(kind_, percent_, row, actors);
			}
			if (closes) {
				close.name = prefix + close.name;
				report(kind_, percent_, close, actors / actorsPerDomain);
			}
			registry_.removeChangeReader(all);
		}

		void withRegistry(ref<const std::function<void(ref<Registry>)>> fn_) {
			const auto engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
			auto& registry = *::hg::engine::ActorModule::get()->getRegistry();
			// Declared after the engine, so it stops its workers first.
			::hg::engine::TestCompScheduler scheduler {};
			engine->getModules().addRootModule(scheduler);
			scheduler.setup(
				::hg::engine::Scheduler::auto_worker_count, ::hg::engine::Scheduler::default_worker_reserve, {}
			);

			fn_(registry);

			// A root module is only removed once no core module is left.
			engine->getModules().removeCoreModule(*::hg::engine::ActorModule::get());
			engine->getModules().removeRootModule(scheduler);
		}

		std::span<const u32> chosenRates() {
			const auto* const only = std::getenv("CHANGEBENCH_ONLY");
			if (only == nullptr) {
				return rates;
			}

			const auto first = std::strtoull(only, nullptr, 10);
			if (first >= rates.size()) {
				ADD_FAILURE() << "CHANGEBENCH_ONLY is an index into the rates, not a percentage.";
				return {};
			}

			return std::span { rates }.subspan(first, 1uLL);
		}

		Vector<ptr<HierarchyComponent>> componentsOf(ref<const Vector<ptr<Actor>>> actors_) {
			Vector<ptr<HierarchyComponent>> components {};
			components.reserve(actors_.size());
			for (auto* const actor : actors_) {
				for (auto* const component : actor->getComponents()) {
					components.emplace_back(component);
				}
			}
			return components;
		}

		void measurePopulation(ref<const Kind> kind_) {
			const auto* const chosen = std::getenv("CHANGEBENCH_ACTORS");
			if (chosen == nullptr) {
				measure(kind_, population);
				return;
			}

			ptr<char> end = nullptr;
			const auto count = std::strtoull(chosen, &end, 10);
			ASSERT_TRUE(end != chosen && *end == '\0') << "CHANGEBENCH_ACTORS";
			ASSERT_GE(count, 1000uLL) << "CHANGEBENCH_ACTORS";
			ASSERT_LE(count, 2'000'000uLL) << "CHANGEBENCH_ACTORS";

			// The rows have no column of their own for the count.
			const auto name = std::format("{}:{}", kind_.name, count);
			measure({ name, kind_.pooled, kind_.componentsPerActor }, static_cast<u32>(count));
		}

		void measure(ref<const Kind> kind_, const u32 actors_) {
			withRegistry(
				[&](ref<Registry> registry_) {
					const auto domain = registry_.acquireDomain();
					const auto actors = createCell(registry_, kind_, domain, actors_);
					ASSERT_EQ(actors.size(), actors_);

					const auto components = componentsOf(actors);
					ASSERT_EQ(components.size(), static_cast<size_t>(actors_) * kind_.componentsPerActor);
					ASSERT_EQ(components.front()->getParentComponent(), nullptr);

					Clock clock {};
					for (const auto rate : chosenRates()) {
						measureRate(registry_, kind_, clock, components, rate, 0u);
						if (kind_.componentsPerActor > 1u) {
							measureRate(registry_, kind_, clock, components, rate, 1u);
						}
						if (rate == 1u && kind_.componentsPerActor <= 3u) {
							measureRate(registry_, kind_, clock, components, rate, 0u, Pick::eNear);
						}
					}

					registry_.debugDestroyLive(domain);
				}
			);
		}

		void measureDomains(ref<const Kind> kind_, const u32 domains_) {
			withRegistry(
				[&](ref<Registry> registry_) {
					Vector<DomainId> domains {};
					Vector<ptr<Actor>> actors {};
					for (auto index = 0u; index < domains_; ++index) {
						domains.emplace_back(registry_.acquireDomain());
						const auto cell = createCell(registry_, kind_, domains.back(), actorsPerDomain);
						actors.insert(actors.end(), cell.begin(), cell.end());
					}
					ASSERT_EQ(actors.size(), static_cast<size_t>(domains_) * actorsPerDomain);
					const auto components = componentsOf(actors);

					Clock clock {};
					for (const auto rate : chosenRates()) {
						measureRate(registry_, kind_, clock, components, rate, 0u, Pick::eSpread);
						measureRate(registry_, kind_, clock, components, rate, 0u, Pick::eWholeDomains);
					}

					for (const auto domain : domains) {
						registry_.debugDestroyLive(domain);
					}
				}
			);
		}

		void measureKinds(ref<const Kind> kind_) {
			withRegistry(
				[&](ref<Registry> registry_) {
					const auto classes = []<size_t... Index_>(std::index_sequence<Index_...>) {
						return std::array<ptr<const ActorClass>, sizeof...(Index_)> { &HeliogrimApi::KindActor<Index_>::actorClass()... };
					}(std::make_index_sequence<kindCount> {});
					const auto wishes = []<size_t... Index_>(std::index_sequence<Index_...>) {
						return std::array {
							ChangeWish::of<HeliogrimApi::KindStub<Index_>>({ .transform = true, .value = true })...
						};
					}(std::make_index_sequence<wantedKinds> {});

					const auto domain = registry_.acquireDomain();
					Vector<ptr<Actor>> actors {};
					actors.reserve(population);
					// In turn, so that every group holds wanted and unwanted places.
					for (auto index = 0u; index < population; ++index) {
						const auto one = registry_.createActors(classes[index % kindCount], 1u, domain);
						actors.insert(actors.end(), one.begin(), one.end());
					}
					ASSERT_EQ(actors.size(), population);
					const auto components = componentsOf(actors);
					ASSERT_EQ(components.size(), population);

					const auto third = registry_.addChangeReader(wishes);
					const auto all = registry_.addChangeReader(
						std::array {
							ChangeWish::of<HierarchyComponent>({ .transform = true, .value = true })
						}
					);

					Clock clock {};
					auto factor = 1.F;
					for (const auto percent : chosenRates()) {
						const auto count = population / 100u * percent;
						Vector<u32> indices(population);
						std::iota(indices.begin(), indices.end(), 0u);
						std::ranges::shuffle(indices, std::mt19937 { 7u });
						indices.resize(count);
						std::ranges::sort(indices);
						const auto wanted = static_cast<size_t>(
							std::ranges::count_if(indices, [](const u32 index_) { return index_ % kindCount < wantedKinds; })
						);

						auto seen = registry_.changes().now();
						auto total = 0.;
						size_t visited = 0uLL;
						ChangeCursor thirdCursor { third };
						ChangeCursor allCursor { all };
						const auto identify = [&](ref<ChangeCursor> cursor_) {
							cursor_.debugReadUpTo(seen);
							registry_.forEachChanged(cursor_, [&](ref<HierarchyComponent>, ChangeKinds) { ++visited; });
						};
						const auto identifyRead = [&](ref<ChangeCursor> cursor_) {
							cursor_.debugReadUpTo(seen);
							registry_.forEachChanged(
								cursor_,
								[&](ref<HierarchyComponent> component_, ChangeKinds) {
									total += static_cast<f64>(component_.getLocalTransform().scale().x);
									++visited;
								}
							);
						};
						std::array readers {
							Row { "third identify", [&] { identify(thirdCursor); }, wanted },
							Row { "third identifyRead", [&] { identifyRead(thirdCursor); }, wanted },
							Row { "all identify", [&] { identify(allCursor); }, count },
							Row { "all identifyRead", [&] { identifyRead(allCursor); }, count }
						};

						for (auto repeat = 0u; repeat <= repeats; ++repeat) {
							// A new value each time, an equal one records nothing.
							const auto next = Transform({}, {}, math::vec3 { factor += 1.F });
							seen = registry_.closeChanges();
							for (const auto index : indices) {
								components[index]->setLocalTransform(next);
							}

							for (auto offset = 0uLL; offset < readers.size(); ++offset) {
								auto& reader = readers[(offset + repeat) % readers.size()];
								visited = 0uLL;
								const auto micros = timeInTask(clock, reader.work);
								EXPECT_EQ(visited, reader.visits) << reader.name;
								if (repeat > 0u) {
									reader.micros.emplace_back(micros);
								}
							}
							sink = sink + total;
						}

						for (auto& row : readers) {
							report(kind_, percent, row, population);
						}
					}

					registry_.removeChangeReader(third);
					registry_.removeChangeReader(all);
					registry_.debugDestroyLive(domain);
				}
			);
		}

		/* One domain of actors each, moved into a fresh one; emptied domains free themselves. */
		void measureCells(ref<const Kind> kind_) {
			const auto engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
			auto& registry = *::hg::engine::ActorModule::get()->getRegistry();
			Clock clock {};

			for (const auto read : { false, true }) {
				Vector<ChangeReaderId> readers {};
				const auto addReader = [&](const bool transform_, const bool value_) {
					readers.emplace_back(
						registry.addChangeReader(
							std::array {
								ChangeWish::of<HierarchyComponent>({ .transform = transform_, .value = value_ })
							}
						)
					);
				};
				if (read) {
					// Equal wishes would share one reader.
					addReader(true, true);
					addReader(true, false);
					addReader(false, true);
				}

				Row create { read ? "cellsCreate read" : "cellsCreate", {}, 0uLL };
				Row move { read ? "cellsMove read" : "cellsMove", {}, 0uLL };
				Row destroy { read ? "cellsDestroy read" : "cellsDestroy", {}, 0uLL };
				for (auto repeat = 0u; repeat <= 3u * repeats; ++repeat) {
					(void) registry.closeChanges();
					Vector<DomainId> sources {};
					Vector<DomainId> targets {};
					for (auto cell = 0u; cell < cellCount; ++cell) {
						sources.emplace_back(registry.acquireDomain());
						targets.emplace_back(registry.acquireDomain());
					}
					Vector<Vector<ptr<Actor>>> cells(cellCount);

					const auto created = clock.time(
						[&] {
							for (auto cell = 0u; cell < cellCount; ++cell) {
								cells[cell] = createCell(registry, kind_, sources[cell], actorsPerCell);
							}
						}
					);
					if (read && repeat == 0u) {
						ChangeCursor cursor { readers.front() };
						size_t served = 0uLL;
						registry.forEachChanged(cursor, [&](ref<HierarchyComponent>, ChangeKinds) { ++served; });
						EXPECT_EQ(served, static_cast<size_t>(cellCount) * actorsPerCell * kind_.componentsPerActor);
					}
					const auto moved = clock.time(
						[&] {
							for (auto cell = 0u; cell < cellCount; ++cell) {
								for (auto& actor : cells[cell]) {
									actor = registry.moveActor(actor, targets[cell]);
								}
							}
							registry.housekeep([](ref<const RelocationTable>) {});
						}
					);
					const auto destroyed = clock.time(
						[&] {
							for (auto& cell : cells) {
								for (auto& actor : cell) {
									if (kind_.pooled) {
										registry.destroyActor(std::move(actor));

									} else {
										registry.destroyArchetypeActor(actor);
									}
								}
							}
							registry.housekeep([](ref<const RelocationTable>) {});
						}
					);

					if (repeat > 0u) {
						create.micros.emplace_back(created);
						move.micros.emplace_back(moved);
						destroy.micros.emplace_back(destroyed);
					}
				}

				for (auto* const row : { &create, &move, &destroy }) {
					report(kind_, 100u, *row, cellCount * actorsPerCell);
				}
				for (const auto reader : readers) {
					registry.removeChangeReader(reader);
				}
			}
		}
	}
}
