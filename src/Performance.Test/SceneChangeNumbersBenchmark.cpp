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
 *
 * Rows: CHANGEBENCH,name,actors,percent,repeats,median us,min us,max us,ns per actor (visits, cells) or per write.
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
}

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

namespace Performance {
	namespace {
		constexpr u32 population = 100'000u;
		constexpr u32 repeats = 7u;
		constexpr u32 cellCount = 10u;
		constexpr u32 actorsPerCell = 1000u;
		constexpr u32 workerCount = 4u;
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

		/** @param position_ position of the changed component in its actor */
		void measureRate(
			ref<Registry> registry_, ref<const Kind> kind_, ref<Clock> clock_,
			const std::span<const ptr<HierarchyComponent>> components_, const u32 percent_, const u32 position_,
			const bool neighbours_ = false
		);

		void measure(ref<const Kind> kind_);

		void measureCells(ref<const Kind> kind_);
	}

	TEST(SceneChangeNumbersBenchmark, DISABLED_Archetype) {
		std::printf("CHANGESIZE,HierarchyComponent,%zu\n", sizeof(HierarchyComponent));
		std::printf("CHANGESIZE,Actor,%zu\n", sizeof(Actor));

		measure(archetype);
	}

	TEST(SceneChangeNumbersBenchmark, DISABLED_Pooled) {
		measure(pooled);
	}

	TEST(SceneChangeNumbersBenchmark, DISABLED_ArchetypePair) {
		measure(archetypePair);
	}

	TEST(SceneChangeNumbersBenchmark, DISABLED_PooledPair) {
		measure(pooledPair);
	}

	TEST(SceneChangeNumbersBenchmark, DISABLED_ArchetypeFamily) {
		measure(archetypeFamily);
	}

	TEST(SceneChangeNumbersBenchmark, DISABLED_PooledFamily) {
		measure(pooledFamily);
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

		void measureRate(
			ref<Registry> registry_, ref<const Kind> kind_, ref<Clock> clock_,
			const std::span<const ptr<HierarchyComponent>> components_, const u32 percent_, const u32 position_,
			const bool neighbours_
		) {
			const auto count = population / 100u * percent_;
			Vector<u32> indices(population);
			std::iota(indices.begin(), indices.end(), 0u);
			if (not neighbours_) {
				std::ranges::shuffle(indices, std::mt19937 { 7u });
			}
			indices.resize(count);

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
			const auto share = count / workerCount;
			std::array writers {
				Row { "write", [&] { writeAll(chosen); }, 0uLL },
				Row { "writeBulk", [&] { HierarchyComponent::setLocalTransforms(chosen, values); }, 0uLL },
				Row { "writeShuffled", [&] { writeAll(shuffled); }, 0uLL },
				Row {
					"writeFour",
					[&] {
						workers.run([&](const u32 worker_) { writeAll(std::span { chosen }.subspan(worker_ * share, share)); });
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
					ChangeWish { .kind = ::hg::refl::query_type_id<HierarchyComponent>::result {}(), .values = { .transform = true, .value = true } }
				}
			);
			// A new cursor for each pass: several passes read since the same number.
			const auto changed = [&](const auto& visit_) {
				ChangeCursor cursor { all };
				cursor.debugReadUpTo(seen);
				registry_.forEachChanged(cursor, visit_);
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
			const auto readChanged = [&] {
				changed([&](ref<HierarchyComponent> component_, ChangeKinds) { read(component_); });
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
						changed([&](ref<HierarchyComponent>, ChangeKinds) { ++visited; });
					},
					once
				},
				Row { "identifyRead", readChanged, once },
				Row {
					"x3 identifyRead",
					[&] {
						for (auto reader = 0u; reader < 3u; ++reader) {
							readChanged();
						}
					},
					3uLL * once
				},
				Row { "scanRead", scan, once },
				Row { "visitAll", [&] { forAll(read); }, components_.size() }
			};

			std::atomic_flag done {};
			// Resolved: a plain thread has no lane to hand down. The clock runs in the task, not around it.
			const auto timeInTask = [&](ref<const Work> work_) {
				f64 micros = 0.;
				done.clear();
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
			};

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
					const auto micros = timeInTask(reader.work);
					EXPECT_EQ(visited, reader.visits) << reader.name;
					if (repeat > 0u) {
						reader.micros.emplace_back(micros);
					}
				}
				sink = sink + total;
			}

			const String prefix = neighbours_ ? "near " :
				kind_.componentsPerActor == 1u ? "" : position_ == 0u ? "root " : "leaf ";
			for (auto& row : writers) {
				row.name = prefix + row.name;
				report(kind_, percent_, row, std::max(count, 1u));
			}
			for (auto& row : readers) {
				row.name = prefix + row.name;
				report(kind_, percent_, row, population);
			}
		}

		void measure(ref<const Kind> kind_) {
			const auto engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
			auto& registry = *::hg::engine::ActorModule::get()->getRegistry();
			// Declared after the engine, so it stops its workers first.
			::hg::engine::TestCompScheduler scheduler {};
			engine->getModules().addRootModule(scheduler);
			scheduler.setup(
				::hg::engine::Scheduler::auto_worker_count, ::hg::engine::Scheduler::default_worker_reserve, {}
			);

			const auto domain = registry.acquireDomain();
			const auto actors = createCell(registry, kind_, domain, population);
			ASSERT_EQ(actors.size(), population);

			Vector<ptr<HierarchyComponent>> components {};
			components.reserve(static_cast<size_t>(population) * kind_.componentsPerActor);
			for (auto* const actor : actors) {
				for (auto* const component : actor->getComponents()) {
					components.emplace_back(component);
				}
			}
			ASSERT_EQ(components.size(), static_cast<size_t>(population) * kind_.componentsPerActor);
			ASSERT_EQ(components.front()->getParentComponent(), nullptr);

			auto first = 0uLL;
			auto last = rates.size();
			if (const auto* const only = std::getenv("CHANGEBENCH_ONLY")) {
				first = std::strtoull(only, nullptr, 10);
				ASSERT_LT(first, rates.size()) << "CHANGEBENCH_ONLY is an index into the rates, not a percentage.";
				last = first + 1uLL;
			}

			Clock clock {};
			for (auto rate = first; rate < last; ++rate) {
				measureRate(registry, kind_, clock, components, rates[rate], 0u);
				if (kind_.componentsPerActor > 1u) {
					measureRate(registry, kind_, clock, components, rates[rate], 1u);
				}
				if (rates[rate] == 1u) {
					measureRate(registry, kind_, clock, components, rates[rate], 0u, true);
				}
			}

			registry.debugDestroyLive(domain);
			// A root module is only removed once no core module is left.
			engine->getModules().removeCoreModule(*::hg::engine::ActorModule::get());
			engine->getModules().removeRootModule(scheduler);
		}

		/* One domain of actors each, moved into a fresh one; emptied domains free themselves. */
		void measureCells(ref<const Kind> kind_) {
			const auto engine = make_uptr<HeliogrimApi::test_engine::SpawnEngine>();
			auto& registry = *::hg::engine::ActorModule::get()->getRegistry();
			Clock clock {};

			Row create { "cellsCreate", {}, 0uLL };
			Row move { "cellsMove", {}, 0uLL };
			Row destroy { "cellsDestroy", {}, 0uLL };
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
		}
	}
}
