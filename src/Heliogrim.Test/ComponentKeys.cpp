#include "pch.h"

/**/

#include "SpawnEngine.hpp"
#include "TestArchetypes.hpp"

import Engine.ACS;
import Engine.Common;

using namespace hg;

namespace HeliogrimApi {
	namespace {
		using test_engine::SpawnEngine;
	}

	TEST(ComponentKeys, SealedSerialsAreEntryOrder) {
		auto engine = make_uptr<SpawnEngine>();
		auto& registry = *::hg::engine::ActorModule::get()->getRegistry();
		const auto& actorClass = TestTank::actorClass();

		auto* const memory = static_cast<ptr<std::byte>>(
			::operator new(static_cast<size_t>(actorClass.desc().stride), std::align_val_t { actorClass.desc().align })
		);
		const auto offsets = actorClass.componentOffsets();
		if (offsets.size() <= 1uLL) {
			::operator delete(memory, std::align_val_t { actorClass.desc().align });
			FAIL() << "TestTank needs more than one component";
		}
		actorClass.ops().construct(memory, 1u, actorClass.desc().stride, engine::acs::ArchetypeInit { registry });
		for (auto i = 0uLL; i < offsets.size(); ++i) {
			const auto* const component = std::launder(reinterpret_cast<ptr<const HierarchyComponent>>(memory + offsets[i]));
			EXPECT_EQ(component->serial(), engine::acs::ComponentSerial { static_cast<u32>(i) });
		}

		auto* const actor = std::launder(reinterpret_cast<ptr<TestTank>>(memory + actorClass.desc().actorOffset));
		EXPECT_EQ(actor->getComponents().size(), offsets.size());

		actorClass.ops().destroy(memory, 1u, actorClass.desc().stride);
		::operator delete(memory, std::align_val_t { actorClass.desc().align });
	}

	TEST(ComponentKeys, PooledSerialsRiseFromZero) {
		auto engine = make_uptr<SpawnEngine>();
		auto actor = CreateActor();
		auto* const root = &actor->addComponent<HierarchyComponent>().value();
		auto* const child = &actor->addComponent<HierarchyComponent>({ .parent = Some(*root) }).value();
		EXPECT_EQ(root->serial(), engine::acs::ComponentSerial { 0u });
		EXPECT_EQ(child->serial(), engine::acs::ComponentSerial { 1u });
	}

	TEST(ComponentKeysDeathTest, AddPastLastSerialFails) {
		auto engine = make_uptr<SpawnEngine>();
		auto actor = CreateActor();
		actor->debugSetNextSerial(static_cast<u32>(engine::acs::invalidSerial) - 1u);

		auto* const root = &actor->addComponent<HierarchyComponent>().value();
		EXPECT_EQ(root->serial(), engine::acs::ComponentSerial { static_cast<u32>(engine::acs::invalidSerial) - 1u });

#if defined(NDEBUG)
		auto& registry = *::hg::engine::ActorModule::get()->getRegistry();
		const auto& pool = engine::acs::Registry::ComponentPool<HierarchyComponent>::getOrCreate();
		const auto pooled = pool.size();
		const auto owned = actor->getComponents().size();

		EXPECT_FALSE(actor->addComponent<HierarchyComponent>().has_value());
		EXPECT_EQ(actor->getComponents().size(), owned);
		// The rejected component waits for housekeeping, which releases it exactly once.
		EXPECT_EQ(pool.size(), pooled + 1uLL);
		registry.housekeeping().commit();
		EXPECT_EQ(pool.size(), pooled);
		registry.housekeeping().commit();
		EXPECT_EQ(pool.size(), pooled);
#else
		EXPECT_DEATH(std::ignore = actor->addComponent<HierarchyComponent>(), "");
#endif
	}

	TEST(ComponentKeys, PooledComponentRefResolves) {
		auto engine = make_uptr<SpawnEngine>();
		auto& registry = *::hg::engine::ActorModule::get()->getRegistry();
		auto actor = CreateActor();
		auto* const root = &actor->addComponent<HierarchyComponent>().value();
		auto* const child = &actor->addComponent<HierarchyComponent>({ .parent = Some(*root) }).value();
		const auto domain = registry.acquireDomain();
		ASSERT_EQ(registry.moveActor(actor.get(), domain), actor.get());
		// Freed with the actor's destruction.
		registry.retireDomain(domain);

		const auto ref = ComponentRef<HierarchyComponent>::of(child).value();
		EXPECT_EQ(ref.key().serial, engine::acs::ComponentSerial { 1u });
		EXPECT_EQ(&ref.get().value(), child);
	}

	TEST(ComponentKeys, RemovedSerialStaysEmpty) {
		auto engine = make_uptr<SpawnEngine>();
		auto& registry = *::hg::engine::ActorModule::get()->getRegistry();
		auto actor = CreateActor();
		auto* const root = &actor->addComponent<HierarchyComponent>().value();
		auto* const a = &actor->addComponent<HierarchyComponent>({ .parent = Some(*root) }).value();
		auto* const b = &actor->addComponent<HierarchyComponent>({ .parent = Some(*root) }).value();
		const auto domain = registry.acquireDomain();
		ASSERT_EQ(registry.moveActor(actor.get(), domain), actor.get());
		// Freed with the actor's destruction.
		registry.retireDomain(domain);

		const auto ra = ComponentRef<HierarchyComponent>::of(a).value();
		const auto rb = ComponentRef<HierarchyComponent>::of(b).value();
		ASSERT_TRUE(ra.get().has_value());
		ASSERT_TRUE(rb.get().has_value());
		actor->destroyComponent(*a);
		auto* const c = &actor->addComponent<HierarchyComponent>({ .parent = Some(*root) }).value();

		EXPECT_FALSE(ra.get().has_value());
		EXPECT_EQ(&rb.get().value(), b);
		EXPECT_EQ(rb.key().serial, engine::acs::ComponentSerial { 2u });
		EXPECT_EQ(ComponentRef<HierarchyComponent>::of(c).value().key().serial, engine::acs::ComponentSerial { 3u });
	}

	TEST(ComponentKeys, DestroyedComponentStaysEmpty) {
		auto engine = make_uptr<SpawnEngine>();
		auto& registry = *::hg::engine::ActorModule::get()->getRegistry();
		auto actor = CreateActor();
		auto* const root = &actor->addComponent<HierarchyComponent>().value();
		auto* const child = &actor->addComponent<HierarchyComponent>({ .parent = Some(*root) }).value();
		const auto domain = registry.acquireDomain();
		ASSERT_EQ(registry.moveActor(actor.get(), domain), actor.get());
		registry.retireDomain(domain);

		const auto ref = ComponentRef<HierarchyComponent>::of(child).value();
		ASSERT_TRUE(ref.get().has_value());
		actor->destroyComponent(*child);
		EXPECT_FALSE(ref.get().has_value());
	}

	TEST(ComponentKeys, VolatileActorHandsOutNoComponentRef) {
		auto engine = make_uptr<SpawnEngine>();
		auto actor = CreateActor();
		auto* const root = &actor->addComponent<HierarchyComponent>().value();
		EXPECT_FALSE(ComponentRef<HierarchyComponent>::of(root).has_value());
	}
}
