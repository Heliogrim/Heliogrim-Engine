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

		auto* const memory = static_cast<std::byte*>(
			::operator new(static_cast<size_t>(actorClass.desc().stride), std::align_val_t { actorClass.desc().align })
		);
		const auto offsets = actorClass.componentOffsets();
		if (offsets.size() <= 1uLL) {
			::operator delete(memory, std::align_val_t { actorClass.desc().align });
			FAIL() << "TestTank needs more than one component";
		}
		actorClass.ops().construct(memory, 1u, actorClass.desc().stride, engine::acs::ArchetypeInit { registry });
		for (auto i = 0uLL; i < offsets.size(); ++i) {
			const auto* const component = std::launder(reinterpret_cast<const HierarchyComponent*>(memory + offsets[i]));
			EXPECT_EQ(component->serial(), engine::acs::ComponentSerial { static_cast<u32>(i) });
		}

		auto* const actor = std::launder(reinterpret_cast<TestTank*>(memory + actorClass.desc().actorOffset));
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
}
