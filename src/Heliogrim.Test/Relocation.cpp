#include "pch.h"

/**/

#include <Engine.ACS/Archetype/ArchetypeDefinition.inl.hpp>

#include "SpawnEngine.hpp"
#include "TestArchetypes.hpp"

import Engine.ACS;
import Engine.Common;
import Engine.Scene;

using namespace HeliogrimApi;
using namespace hg;

// gtest TEST bodies declare a member function TestBody(), which hides the fixture archetype of that name.
using Body = HeliogrimApi::TestBody;

namespace HeliogrimApi {
	namespace {
		[[nodiscard]] ptr<const std::byte> bytes(const ptr<const void> p_) noexcept {
			return static_cast<const std::byte*>(p_);
		}

		/* Holds raw component pointers the way render and physics models do, and rebinds them through the table. */
		class MockSceneSystem final :
			public engine::scene::SceneSystemBase {
		public:
			Vector<ptr<HierarchyComponent>> owners {};

			void prepare() override {}

			void cleanup() override {}

			void broadcast(engine::scene::SceneBroadcastFlags) override {}

			void update(engine::scene::SceneUpdateFlags) override {}

			void postprocess(engine::scene::ScenePostProcessFlags) override {}

			void add(const ptr<const MetaClass>, std::span<const ptr<SceneComponent>>) override {}

			void remove(const ptr<const MetaClass>, std::span<const ptr<const SceneComponent>>) override {}

			void clear() override {}

			Vector<u64> epochs {};

			void relocate(ref<const engine::acs::RelocationTable> table_) override {
				epochs.emplace_back(engine::acs::Epoch::current());
				for (auto& owner : owners) {
					if (auto* const to = table_.lookup(bytes(owner)); to != nullptr) {
						owner = reinterpret_cast<ptr<HierarchyComponent>>(to);
					}
				}
			}
		};

		class Relocation :
			public ::testing::Test {
		protected:
			void SetUp() override {
				_engine = make_uptr<test_engine::SpawnEngine>();
				_domain = registry().acquireDomain();
				_actors = registry().createActors(&Body::actorClass(), 3uLL, _domain);
			}

			void TearDown() override {
				// Tests destroy and move actors, so `_actors` may be stale; destroy what the domain still holds.
				registry().debugDestroyLive(_domain);
				_actors.clear();
				_engine.reset();
			}

			uptr<test_engine::SpawnEngine> _engine;
			engine::acs::DomainId _domain {};
			Vector<ptr<Actor>> _actors;

			[[nodiscard]] ref<engine::acs::Registry> registry() const noexcept {
				return *engine::ActorModule::get()->getRegistry();
			}

			// Empties chunk 0, the only chunk, so every actor lands in a fresh chunk.
			[[nodiscard]] engine::acs::RelocationTable moveAll() {
				registry().relocation().enqueue(registry().debugMoveRequest(_domain, &Body::actorClass(), 0u).value());
				auto tables = registry().relocation().apply();
				EXPECT_EQ(tables.size(), 1uLL);
				engine::acs::Epoch::bump();
				return ::hg::move(tables.front());
			}
		};
	}

	TEST_F(Relocation, ActorRefRefreshes) {
		auto* const actor = _actors[1];
		ASSERT_TRUE(actor->getRootComponent().has_value());
		auto* const root = &actor->getRootComponent().value();

		const auto actorRef = ActorRef<Body>::of(static_cast<ptr<const Body>>(actor)).value();
		const auto componentRef = ComponentRef<HierarchyComponent>::of(root).value();
		ASSERT_EQ(componentRef.key().serial, root->serial());
		ASSERT_TRUE(actorRef.get().has_value());
		EXPECT_EQ(static_cast<ptr<Actor>>(&actorRef.get().value()), actor);
		EXPECT_EQ(&componentRef.get().value(), root);

		const auto table = moveAll();
		auto* const moved = reinterpret_cast<ptr<Actor>>(table.lookup(bytes(actor)));
		ASSERT_NE(moved, nullptr);
		ASSERT_NE(moved, actor);

		ASSERT_TRUE(actorRef.get().has_value());
		EXPECT_EQ(static_cast<ptr<Actor>>(&actorRef.get().value()), moved);
		EXPECT_EQ(bytes(&componentRef.get().value()), table.lookup(bytes(root)));

		// Detached actors have keys but no refs; refs name mounted actors only.
		const auto detached = registry().createActors(&Body::actorClass(), 1uLL, engine::acs::volatileDomain);
		EXPECT_FALSE(ActorRef<Body>::of(static_cast<ptr<const Body>>(detached.front())).has_value());
	}

	TEST_F(Relocation, ComponentParentsValid) {
		auto* const actor = _actors[0];
		auto* const oldRoot = &actor->getRootComponent().value();
		const auto expected = std::ranges::distance(actor->getComponents());

		const auto table = moveAll();
		auto* const moved = reinterpret_cast<ptr<Actor>>(table.lookup(bytes(actor)));
		ASSERT_NE(moved, nullptr);

		// The archetype relocate op re-stamps owner and parent; every link must point into the new slot.
		size_t count = 0uLL;
		for (auto* const component : moved->getComponents()) {
			++count;
			EXPECT_EQ(component->getOwner(), moved);
			if (auto* const parent = component->getParentComponent(); parent != nullptr) {
				EXPECT_EQ(parent->getOwner(), moved);
				EXPECT_EQ(table.lookup(bytes(parent)), nullptr);
			}
		}
		EXPECT_EQ(count, static_cast<size_t>(expected));

		// A component outside the slot that still points at the old slot is remapped by relocate().
		HierarchyComponent stray {
			generate_component_guid(),
			CachedActorPointer { .guid = moved->guid(), .cached = actor },
			ptr<HierarchyComponent> { oldRoot }
		};
		stray.relocate(table);
		EXPECT_EQ(stray.getOwner(), moved);
		EXPECT_EQ(bytes(stray.getParentComponent()), table.lookup(bytes(oldRoot)));
		EXPECT_EQ(stray.getParentComponent(), &moved->getRootComponent().value());
	}

	TEST_F(Relocation, SceneModelRebinds) {
		MockSceneSystem system {};
		Vector<ptr<const std::byte>> before {};
		for (auto* const actor : _actors) {
			for (auto* const component : actor->getComponents()) {
				system.owners.emplace_back(component);
				before.emplace_back(bytes(component));
			}
		}

		const auto table = moveAll();
		engine::scene::SceneSystemBase& base = system;
		base.relocate(table);

		ASSERT_EQ(system.owners.size(), before.size());
		for (size_t index = 0uLL; index < before.size(); ++index) {
			EXPECT_EQ(bytes(system.owners[index]), table.lookup(before[index]));
			// The rebound component's owner already lives in the new slot.
			EXPECT_EQ(table.lookup(bytes(system.owners[index]->getOwner())), nullptr);
		}
	}

	TEST_F(Relocation, ReclaimInvalidatesRefs) {
		const auto actorRef = ActorRef<Body>::of(static_cast<ptr<const Body>>(_actors[2])).value();
		ASSERT_TRUE(actorRef.get().has_value());

		registry().destroyArchetypeActor(_actors[2]);
		const auto before = engine::acs::Epoch::current();
		registry().housekeep([](ref<const engine::acs::RelocationTable>) {});

		// Reclaim alone must bump, or the ref keeps serving the cached (now reusable) slot.
		EXPECT_EQ(engine::acs::Epoch::current(), before + 1uLL);
		EXPECT_FALSE(actorRef.get().has_value());

		// Nothing retired and nothing moved: no bump.
		registry().housekeep([](ref<const engine::acs::RelocationTable>) {});
		EXPECT_EQ(engine::acs::Epoch::current(), before + 1uLL);
	}

	TEST_F(Relocation, DestroyInvalidatesRefsBeforeHousekeep) {
		auto* const actor = _actors[1];
		const auto actorRef = ActorRef<Body>::of(static_cast<ptr<const Body>>(actor)).value();
		const auto componentRef = ComponentRef<HierarchyComponent>::of(&actor->getRootComponent().value()).value();
		ASSERT_TRUE(actorRef.get().has_value());
		ASSERT_TRUE(componentRef.get().has_value());

		registry().destroyArchetypeActor(actor);
		EXPECT_FALSE(actorRef.get().has_value());
		EXPECT_FALSE(componentRef.get().has_value());
	}

	TEST_F(Relocation, CorruptSerialDoesNotResolve) {
		auto* const actor = _actors[1];
		auto componentRef = ComponentRef<HierarchyComponent>::of(&actor->getRootComponent().value()).value();
		ASSERT_TRUE(componentRef.get().has_value());

		// As a corrupt layout fixup would restore it: same live actor, serial past the component list.
		::hg::engine::acs::RefAccess::key(componentRef).serial = ::hg::engine::acs::ComponentSerial { 1000u };
		::hg::engine::acs::RefAccess::epoch(componentRef) = ~0uLL;
		EXPECT_FALSE(componentRef.get().has_value());
	}

	TEST_F(Relocation, ReusedSlotDoesNotResolveComponentKey) {
		auto* const victim = _actors[2];
		const auto componentRef = ComponentRef<HierarchyComponent>::of(&victim->getRootComponent().value()).value();
		const auto key = componentRef.key();
		ASSERT_TRUE(componentRef.get().has_value());

		registry().destroyArchetypeActor(victim);
		registry().housekeep([](ref<const engine::acs::RelocationTable>) {});
		const auto fresh = registry().createActors(&Body::actorClass(), 1uLL, _domain);
		ASSERT_EQ(fresh.size(), 1uLL);
		ASSERT_EQ(registry().handleOf(*fresh.front()).location(), key.owner);
		EXPECT_NE(registry().handleOf(*fresh.front()).uid(), key.actor);

		EXPECT_EQ(registry().resolveComponent(key, refl::TypeId<HierarchyComponent>()), nullptr);
		EXPECT_FALSE(componentRef.get().has_value());
	}

	TEST_F(Relocation, MoveKeepsOldKeyResolvable) {
		auto* const actor = _actors[1];
		const auto key = registry().handleOf(*actor);
		const auto other = registry().acquireDomain();
		auto* const moved = registry().moveActor(actor, other);
		ASSERT_NE(moved, actor);
		EXPECT_EQ(registry().resolve(key), moved);
		EXPECT_EQ(registry().handleOf(*moved).uid(), key.uid());
		EXPECT_EQ(registry().handleOf(*moved).domain(), other);
		registry().debugDestroyLive(other);
	}

	TEST_F(Relocation, TwoMovesResolveFromFirstKey) {
		auto* const actor = _actors[0];
		const auto key = registry().handleOf(*actor);
		const auto b = registry().acquireDomain();
		const auto c = registry().acquireDomain();
		auto* const atC = registry().moveActor(registry().moveActor(actor, b), c);
		EXPECT_EQ(registry().resolve(key), atC);
		EXPECT_EQ(registry().debugMovedCount(), 1u);
		registry().debugDestroyLive(c);
		registry().releaseDomain(b);
	}

	TEST_F(Relocation, KeyIntoFreedDomainHeals) {
		const auto target = registry().acquireDomain();
		// Occupy the spare first, so emptying _domain really frees its id instead of keeping it as spare.
		const auto decoy = registry().acquireDomain();
		auto* const decoyActor = registry().createActors(&Body::actorClass(), 1uLL, decoy).front();
		auto* const decoyMoved = registry().moveActor(decoyActor, target);
		auto keys = Vector<engine::acs::Handle> {};
		auto movedActors = Vector<ptr<Actor>> {};
		for (auto* const actor : _actors) {
			keys.push_back(registry().handleOf(*actor));
			movedActors.push_back(registry().moveActor(actor, target));
		}
		// The spare is handed out first; the next acquire reissues the freed id as a new domain.
		const auto spare = registry().acquireDomain();
		const auto reused = registry().acquireDomain();
		ASSERT_EQ(reused, _domain);
		ASSERT_NE(spare, _domain);
		const auto fresh = registry().createActors(&Body::actorClass(), 3uLL, reused);
		for (auto i = 0uz; i < keys.size(); ++i) {
			EXPECT_EQ(registry().resolve(keys[i]), movedActors[i]);
		}
		EXPECT_NE(decoyMoved, nullptr);
		registry().debugDestroyLive(reused);
		registry().debugDestroyLive(target);
		_actors.clear();
	}

	TEST_F(Relocation, PooledHomingMakesNoMoveEntry) {
		auto* const actor = registry().createActor<Actor>(engine::acs::volatileDomain, ActorInitializer { registry() });
		auto* const homed = registry().moveActor(actor, _domain);
		EXPECT_EQ(homed, actor);
		EXPECT_EQ(registry().debugMovedCount(), 0u);
		EXPECT_EQ(registry().resolve(registry().handleOf(*homed)), homed);
		registry().destroyActor(ptr<Actor> { homed });
	}

	TEST_F(Relocation, RoundTripResolvesFromBothKeys) {
		auto* const actor = _actors[2];
		const auto keyA = registry().handleOf(*actor);
		const auto other = registry().acquireDomain();
		auto* const atB = registry().moveActor(actor, other);
		const auto keyB = registry().handleOf(*atB);
		auto* const backAtA = registry().moveActor(atB, _domain);
		EXPECT_EQ(registry().resolve(keyA), backAtA);
		EXPECT_EQ(registry().resolve(keyB), backAtA);
		EXPECT_EQ(registry().debugMovedCount(), 1u);
		registry().debugDestroyLive(other);
	}

	TEST_F(Relocation, PooledMoveResolvesOldKey) {
		auto* const actor = registry().createActor<Actor>(_domain, ActorInitializer { registry() });
		const auto key = registry().handleOf(*actor);
		const auto other = registry().acquireDomain();
		EXPECT_EQ(registry().moveActor(actor, other), actor);
		EXPECT_EQ(registry().resolve(key), actor);
		registry().destroyActor(ptr<Actor> { actor });
		EXPECT_EQ(registry().resolve(key), nullptr);
		EXPECT_EQ(registry().debugMovedCount(), 0u);
	}

	TEST_F(Relocation, HomingMakesNoMoveEntry) {
		auto volatileActor = CreateActor(&Body::actorClass());
		auto* const homed = registry().moveActor(volatileActor.get(), _domain);
		EXPECT_EQ(registry().debugMovedCount(), 0u);
		EXPECT_EQ(registry().resolve(registry().handleOf(*homed)), homed);
		(void)volatileActor.release();
	}

	TEST_F(Relocation, MoveMapEmptyAfterDestroy) {
		const auto other = registry().acquireDomain();
		auto* const moved = registry().moveActor(_actors[2], other);
		ASSERT_EQ(registry().debugMovedCount(), 1u);
		registry().destroyArchetypeActor(moved);
		EXPECT_EQ(registry().debugMovedCount(), 0u);
	}

	TEST_F(Relocation, MultiChunkApplySkipsStale) {
		const auto* const region = registry().region(_domain, &Body::actorClass());
		ASSERT_NE(region, nullptr);
		for (size_t guard = 0uLL; region->chunkCount() < 2u && guard < 100000uLL; ++guard) {
			const auto more = registry().createActors(&Body::actorClass(), 1uLL, _domain);
			_actors.insert(_actors.end(), more.begin(), more.end());
		}
		ASSERT_EQ(region->chunkCount(), 2u);

		Vector<ActorRef<Body>> refs {};
		for (auto* const actor : _actors) {
			refs.emplace_back(ActorRef<Body>::of(static_cast<ptr<const Body>>(actor)).value());
		}

		// Ascending enqueue on purpose: apply must reorder so chunk 0's move cannot shift chunk 1.
		auto& barrier = registry().relocation();
		barrier.enqueue(registry().debugMoveRequest(_domain, &Body::actorClass(), 0u).value());
		barrier.enqueue(registry().debugMoveRequest(_domain, &Body::actorClass(), 1u).value());
		barrier.enqueue(registry().debugMoveRequest(_domain, &Body::actorClass(), 1u).value());
		barrier.enqueue(registry().debugMoveRequest(_domain, &Body::actorClass(), 99u).value());
		barrier.enqueue(engine::acs::MoveRequest { nullptr, 0u, nullptr, 0u });

		// Absent class in a domain creates no region.
		const auto empty = registry().acquireDomain();
		EXPECT_FALSE(registry().debugMoveRequest(empty, &Body::actorClass(), 0u).has_value());
		EXPECT_EQ(registry().region(empty, &Body::actorClass()), nullptr);

		size_t tables = 0uLL;
		registry().housekeep([&tables](ref<const engine::acs::RelocationTable>) { ++tables; });
		EXPECT_EQ(tables, 2uLL);

		for (const auto& actorRef : refs) {
			ASSERT_TRUE(actorRef.get().has_value());
			auto* const actor = static_cast<ptr<Actor>>(&actorRef.get().value());
			EXPECT_EQ(registry().handleOf(*actor), actorRef.handle());
			EXPECT_EQ(actor->getRootComponent().value().getOwner(), actor);
		}
	}

	TEST_F(Relocation, ReleaseDomainDropsPendingMoves) {
		registry().relocation().enqueue(registry().debugMoveRequest(_domain, &Body::actorClass(), 0u).value());
		// releaseDomain is strict: a domain with live actors asserts.
		for (auto* const actor : _actors) {
			registry().destroyArchetypeActor(actor);
		}
		registry().releaseDomain(_domain);
		_actors.clear();

		size_t tables = 0uLL;
		registry().housekeep([&tables](ref<const engine::acs::RelocationTable>) { ++tables; });
		EXPECT_EQ(tables, 0uLL);
	}

	TEST_F(Relocation, ResolveMissReturnsNull) {
		const auto key = registry().handleOf(*_actors[0]);
		ASSERT_NE(key, engine::acs::Handle {});

		// A forged uid at a live location misses.
		EXPECT_NE(registry().resolve(key), nullptr);
		EXPECT_EQ(registry().resolve(engine::acs::Handle::make(engine::acs::nextUid(), key.location())), nullptr);

		registry().destroyArchetypeActor(_actors[0]);
		EXPECT_EQ(registry().resolve(key), nullptr);

		// A key of a domain that does not exist misses the same way.
		EXPECT_EQ(registry().resolve(engine::acs::Handle::make(engine::acs::nextUid(), engine::acs::Location::make(engine::acs::DomainId { 4000u }, engine::acs::SlotIndex { 1u }))), nullptr);
	}

	using RelocationDeathTest = Relocation;

	TEST_F(RelocationDeathTest, ReleaseDomainWithLiveActorAsserts) {
		const auto key = registry().handleOf(*_actors[0]);
#if defined(NDEBUG)
		registry().releaseDomain(_domain);
		EXPECT_EQ(registry().debugLiveEntries(_domain), 0u);
		EXPECT_EQ(registry().resolve(key), nullptr);
#else
		EXPECT_DEATH(registry().releaseDomain(_domain), "");
#endif
		// Release builds destroyed the actors already; debug builds died in the child and still hold them.
		_actors.clear();
	}

	TEST_F(Relocation, MoveAppliesBeforeReclaim) {
		const auto* const region = registry().region(_domain, &Body::actorClass());
		ASSERT_NE(region, nullptr);
		for (size_t guard = 0uLL; region->chunkCount() < 2u && guard < 100000uLL; ++guard) {
			const auto more = registry().createActors(&Body::actorClass(), 1uLL, _domain);
			_actors.insert(_actors.end(), more.begin(), more.end());
		}
		ASSERT_EQ(region->chunkCount(), 2u);

		// Only the last actor lives in chunk 1; emptying chunk 0 makes reclaim free it and shift chunk 1 to index 0.
		const auto lastRef = ActorRef<Body>::of(static_cast<ptr<const Body>>(_actors.back())).value();
		for (size_t index = 0uLL; index + 1uLL < _actors.size(); ++index) {
			registry().destroyArchetypeActor(_actors[index]);
		}

		registry().relocation().enqueue(registry().debugMoveRequest(_domain, &Body::actorClass(), 1u).value());
		size_t tables = 0uLL;
		registry().housekeep([&tables](ref<const engine::acs::RelocationTable>) { ++tables; });
		EXPECT_EQ(tables, 1uLL);

		ASSERT_TRUE(lastRef.get().has_value());
		auto* const moved = static_cast<ptr<Actor>>(&lastRef.get().value());
		EXPECT_NE(moved, _actors.back());
		EXPECT_EQ(registry().handleOf(*moved), lastRef.handle());
		_actors.clear();
	}

	TEST_F(Relocation, HousekeepOrder) {
		auto* const actor = _actors[0];
		auto* const root = &actor->getRootComponent().value();
		const auto actorRef = ActorRef<Body>::of(static_cast<ptr<const Body>>(actor)).value();
		ASSERT_TRUE(actorRef.get().has_value());

		auto* const outside = reinterpret_cast<ptr<HierarchyComponent>>(&_domain);
		MockSceneSystem system {};
		system.owners = { root, nullptr, outside };

		registry().relocation().enqueue(registry().debugMoveRequest(_domain, &Body::actorClass(), 0u).value());
		const auto before = engine::acs::Epoch::current();
		engine::scene::SceneSystemBase& base = system;
		registry().housekeep([&base](ref<const engine::acs::RelocationTable> table_) { base.relocate(table_); });

		// Relocate runs before the bump, exactly once per table.
		ASSERT_EQ(system.epochs.size(), 1uLL);
		EXPECT_EQ(system.epochs.front(), before);
		EXPECT_EQ(engine::acs::Epoch::current(), before + 1uLL);

		auto* const moved = static_cast<ptr<Actor>>(&actorRef.get().value());
		EXPECT_NE(moved, actor);
		EXPECT_EQ(system.owners[0], &moved->getRootComponent().value());
		EXPECT_EQ(system.owners[1], nullptr);
		EXPECT_EQ(system.owners[2], outside);
	}
}

namespace HeliogrimApi {
	TEST_F(Relocation, ActorRefWrongClassDoesNotResolve) {
		// As a loaded ref would restore it: a live handle whose actor is not of the ref's class.
		ActorRef<TestTank> forged {};
		::hg::engine::acs::RefAccess::handle(forged) = registry().handleOf(*_actors[1]);
		EXPECT_FALSE(forged.get().has_value());

		ActorRef<Actor> base {};
		::hg::engine::acs::RefAccess::handle(base) = registry().handleOf(*_actors[1]);
		EXPECT_TRUE(base.get().has_value());
	}

	TEST_F(Relocation, ComponentRefWrongEntryTypeDoesNotResolve) {
		auto* const actor = _actors[1];
		const auto root = ComponentRef<HierarchyComponent>::of(&actor->getRootComponent().value()).value();

		// Right serial, but the entry there is a BodyStub, not a CameraStub.
		ComponentRef<CameraStub> forged {};
		::hg::engine::acs::RefAccess::key(forged) = root.key();
		EXPECT_FALSE(forged.get().has_value());
	}

	TEST_F(Relocation, ComponentSerialExtremesDoNotResolve) {
		const auto handle = registry().handleOf(*_actors[1]);
		for (const auto serial : { ::hg::engine::acs::invalidSerial, ::hg::engine::acs::ComponentSerial { ~0u - 1u } }) {
			ComponentRef<HierarchyComponent> forged {};
			::hg::engine::acs::RefAccess::key(forged) = { handle.uid(), handle.location(), serial };
			EXPECT_FALSE(forged.get().has_value()) << static_cast<u32>(serial);
		}
	}

	TEST_F(Relocation, RefsHealAfterTwoMoves) {
		auto* const actor = _actors[1];
		const auto actorRef = ActorRef<Body>::of(static_cast<ptr<const Body>>(actor)).value();
		const auto componentRef = ComponentRef<HierarchyComponent>::of(&actor->getRootComponent().value()).value();
		const auto b = registry().acquireDomain();
		const auto c = registry().acquireDomain();
		auto* const atC = registry().moveActor(registry().moveActor(actor, b), c);
		ASSERT_TRUE(actorRef.get().has_value());
		EXPECT_EQ(static_cast<ptr<Actor>>(&actorRef.get().value()), atC);
		EXPECT_EQ(actorRef.handle().domain(), c);
		ASSERT_TRUE(componentRef.get().has_value());
		EXPECT_EQ(componentRef.key().owner, registry().handleOf(*atC).location());
		registry().destroyArchetypeActor(atC);
		EXPECT_FALSE(actorRef.get().has_value());
		EXPECT_FALSE(componentRef.get().has_value());
		registry().releaseDomain(b);
	}
}
