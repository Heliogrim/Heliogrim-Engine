#include "pch.h"

/**/

import Engine.ACS;
import Engine.ACS.Reactor;
import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;
namespace acs = hg::engine::acs;
using WhatOf = decltype(acs::ReactorBuildError::what);

namespace Acs {
	namespace {
		struct Vitals {
			struct Damage :
				Message<Vitals> {
				s32 amount;
			};

			s32 health;
			s32 incomingHeal;
		};

		struct Shield {
			s32 points;
		};

		struct Mana {
			s32 value;
		};

		struct Aura {};

		struct Spark {};

		void applyShield(ref<Inbox<Vitals::Damage>>, ref<Shield>);

		void takeDamage(ref<const Inbox<Vitals::Damage>>, ref<Vitals>);

		void clampHealth(ref<Vitals>);

		void healAgain(ref<Vitals>);

		void checkDeath(ref<const Vitals>, const Target);

		void drainMana(ref<Mana>);

		void grantMana(ref<Mana>);

		void glow(ref<Aura>);

		void fizzle(ref<Spark>);

		void writesXReadsY(ref<Shield>, ref<const Mana>);

		void writesYReadsX(ref<Mana>, ref<const Shield>);

		void notRegistered(ref<Aura>);

		using Kind = ReactorBuildError::Kind;

		[[nodiscard]] u16 positionOf(ref<const ReactorTables> tables_, const ReactorId id_);

		[[nodiscard]] u16 levelOf(ref<const ReactorTables> tables_, const ReactorId id_);

		constexpr auto id(const u16 i_) {
			return ReactorId { i_ };
		}
	}

	TEST(ReactorBuildOrder, WriterBeforeReaderDerived) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&checkDeath).wakeOn<Vitals>();
		registry.registerReactor(&takeDamage);
		registry.registerReactor(&applyShield);

		const auto built = buildReactorTables(registry, {});
		ASSERT_TRUE(built.has_value());
		EXPECT_LT(positionOf(*built, id(2)), positionOf(*built, id(1)));
		EXPECT_LT(positionOf(*built, id(1)), positionOf(*built, id(0)));
		EXPECT_EQ(levelOf(*built, id(2)), 0u);
		EXPECT_EQ(levelOf(*built, id(1)), 1u);
		EXPECT_EQ(levelOf(*built, id(0)), 2u);
	}

	TEST(ReactorBuildOrder, DisjointSetsShareALevel) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&glow);
		registry.registerReactor(&fizzle);
		const auto built = buildReactorTables(registry, {});
		ASSERT_TRUE(built.has_value());
		EXPECT_EQ(levelOf(*built, id(0)), 0u);
		EXPECT_EQ(levelOf(*built, id(1)), 0u);
		EXPECT_EQ(positionOf(*built, id(0)), 0u);
		EXPECT_EQ(positionOf(*built, id(1)), 1u);
	}

	TEST(ReactorBuildOrder, UnorderedTiesFollowRegistration) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&fizzle);
		registry.registerReactor(&glow);
		const auto built = buildReactorTables(registry, {});
		ASSERT_TRUE(built.has_value());
		EXPECT_EQ(built->rows[0].id, id(0));
		EXPECT_EQ(built->rows[1].id, id(1));
		EXPECT_EQ(positionOf(*built, id(0)), 0u);
		EXPECT_EQ(positionOf(*built, id(1)), 1u);
	}

	TEST(ReactorBuildOrder, TablesCarryEmitsAndSettings) {
		auto table = MessageTable {};
		const auto heal = *table.registerAccumulator<&Vitals::incomingHeal, Sum>();
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&glow).emits(&Vitals::incomingHeal).maxDt(0.5F).mount(ReactorStage::ePrePhysics);
		registry.registerReactor(&fizzle).emits<Vitals::Damage>().emits(&Vitals::incomingHeal);
		const auto built = buildReactorTables(registry, {});
		ASSERT_TRUE(built.has_value());
		const auto damage = *table.find<Vitals::Damage>();
		ASSERT_EQ(built->emitList.size(), 3uz);
		ASSERT_EQ(built->rows.size(), 2uz);
		EXPECT_EQ(built->rows[0].emits.begin, 0u);
		EXPECT_EQ(built->rows[0].emits.count, 1u);
		EXPECT_EQ(built->rows[1].emits.begin, 1u);
		EXPECT_EQ(built->rows[1].emits.count, 2u);
		EXPECT_EQ(built->emitList[0].message, heal);
		EXPECT_EQ(built->emitList[1].message, damage);
		EXPECT_EQ(built->emitList[2].message, heal);
		EXPECT_EQ(built->rows[0].mounts, static_cast<u8>(ReactorStage::ePrePhysics));
		ASSERT_TRUE(built->rows[0].maxDt.has_value());
		EXPECT_EQ(*built->rows[0].maxDt, 0.5F);
		EXPECT_EQ(built->rows[1].mounts, static_cast<u8>(ReactorStage::eAll));
		EXPECT_FALSE(built->rows[1].maxDt.has_value());
	}

	TEST(ReactorBuildOrder, TwoWritersNeedAnOrder) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&drainMana);
		registry.registerReactor(&grantMana);
		const auto built = buildReactorTables(registry, {});
		ASSERT_FALSE(built.has_value());
		ASSERT_EQ(built.error().size(), 1uz);
		const auto& error = built.error()[0];
		EXPECT_EQ(error.kind, Kind::eUnorderedWriters);
		ASSERT_EQ(error.reactors.size(), 2uz);
		EXPECT_EQ(error.reactors[0], id(0));
		EXPECT_EQ(error.reactors[1], id(1));
		EXPECT_EQ(error.what, WhatOf { acs::ComponentTag::of<Mana>() });
	}

	TEST(ReactorBuildOrder, DeclaredOrderResolvesWriters) {
		{
			auto table = MessageTable {};
			auto registry = ReactorRegistry { table };
			registry.registerReactor(&grantMana);
			registry.registerReactor(&drainMana).before(&grantMana);
			const auto built = buildReactorTables(registry, {});
			ASSERT_TRUE(built.has_value());
			EXPECT_LT(positionOf(*built, id(1)), positionOf(*built, id(0)));
		}
		{
			auto table = MessageTable {};
			auto registry = ReactorRegistry { table };
			registry.registerReactor(&grantMana);
			registry.registerReactor(&drainMana);
			registry.order({ ReactorFn::of(&drainMana), ReactorFn::of(&grantMana) });
			const auto built = buildReactorTables(registry, {});
			ASSERT_TRUE(built.has_value());
			EXPECT_LT(positionOf(*built, id(1)), positionOf(*built, id(0)));
		}
	}

	TEST(ReactorBuildOrder, AllUnorderedPairsReported) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&takeDamage);
		registry.registerReactor(&clampHealth);
		registry.registerReactor(&healAgain);
		const auto built = buildReactorTables(registry, {});
		ASSERT_FALSE(built.has_value());
		ASSERT_EQ(built.error().size(), 3uz);
		const auto pairs = Array<Array<u16, 2>, 3> { { { 0u, 1u }, { 0u, 2u }, { 1u, 2u } } };
		for (size_t i = 0uz; i < 3uz; ++i) {
			const auto& error = built.error()[i];
			EXPECT_EQ(error.kind, Kind::eUnorderedWriters);
			ASSERT_EQ(error.reactors.size(), 2uz);
			EXPECT_EQ(error.reactors[0], id(pairs[i][0]));
			EXPECT_EQ(error.reactors[1], id(pairs[i][1]));
			EXPECT_EQ(error.what, WhatOf { acs::ComponentTag::of<Vitals>() });
		}
	}

	TEST(ReactorBuildOrder, ClampBeforeReader) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&checkDeath).wakeOn<Vitals>();
		registry.registerReactor(&clampHealth);
		registry.registerReactor(&takeDamage).before(&clampHealth);
		const auto built = buildReactorTables(registry, {});
		ASSERT_TRUE(built.has_value());
		EXPECT_LT(positionOf(*built, id(2)), positionOf(*built, id(1)));
		EXPECT_LT(positionOf(*built, id(1)), positionOf(*built, id(0)));
	}

	TEST(ReactorBuildOrder, ReaderDeclaredBeforeWriterStands) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&clampHealth);
		registry.registerReactor(&checkDeath).before(&clampHealth);
		const auto built = buildReactorTables(registry, {});
		ASSERT_TRUE(built.has_value());
		EXPECT_LT(positionOf(*built, id(1)), positionOf(*built, id(0)));
		EXPECT_EQ(levelOf(*built, id(0)), 1u);
	}

	TEST(ReactorBuildOrder, CycleIsAHardStop) {
		{
			auto table = MessageTable {};
			auto registry = ReactorRegistry { table };
			registry.registerReactor(&writesXReadsY);
			registry.registerReactor(&writesYReadsX);
			const auto built = buildReactorTables(registry, {});
			ASSERT_FALSE(built.has_value());
			ASSERT_EQ(built.error().size(), 1uz);
			EXPECT_EQ(built.error()[0].kind, Kind::eOrderCycle);
			ASSERT_EQ(built.error()[0].reactors.size(), 2uz);
			// Edge order: A -> B -> A; the cycle starts at whichever node the walk met first.
			EXPECT_NE(built.error()[0].reactors[0], built.error()[0].reactors[1]);
			EXPECT_TRUE(built.error()[0].reactors[0] == id(0) || built.error()[0].reactors[0] == id(1));
			EXPECT_TRUE(built.error()[0].reactors[1] == id(0) || built.error()[0].reactors[1] == id(1));
		}
		{
			auto table = MessageTable {};
			auto registry = ReactorRegistry { table };
			registry.registerReactor(&glow).before(&fizzle);
			registry.registerReactor(&fizzle).before(&glow);
			const auto built = buildReactorTables(registry, {});
			ASSERT_FALSE(built.has_value());
			ASSERT_EQ(built.error().size(), 1uz);
			EXPECT_EQ(built.error()[0].kind, Kind::eOrderCycle);
			ASSERT_EQ(built.error()[0].reactors.size(), 2uz);
			EXPECT_NE(built.error()[0].reactors[0], built.error()[0].reactors[1]);
			EXPECT_TRUE(built.error()[0].reactors[0] == id(0) || built.error()[0].reactors[0] == id(1));
			EXPECT_TRUE(built.error()[0].reactors[1] == id(0) || built.error()[0].reactors[1] == id(1));
		}
	}

	TEST(ReactorBuildOrder, UnknownBeforeTarget) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&glow).before(&notRegistered);
		const auto built = buildReactorTables(registry, {});
		ASSERT_FALSE(built.has_value());
		ASSERT_EQ(built.error().size(), 1uz);
		EXPECT_EQ(built.error()[0].kind, Kind::eUnknownReactor);
		EXPECT_EQ(built.error()[0].what, WhatOf { ReactorFn::of(&notRegistered) });
		ASSERT_EQ(built.error()[0].reactors.size(), 1uz);
		EXPECT_EQ(built.error()[0].reactors[0], id(0));
	}

	TEST(ReactorBuildOrder, DuplicateRegistration) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&glow);
		registry.registerReactor(&glow);
		const auto built = buildReactorTables(registry, {});
		ASSERT_FALSE(built.has_value());
		ASSERT_EQ(built.error().size(), 1uz);
		EXPECT_EQ(built.error()[0].kind, Kind::eDuplicateReactor);
		ASSERT_EQ(built.error()[0].reactors.size(), 2uz);
		EXPECT_EQ(built.error()[0].reactors[0], id(0));
		EXPECT_EQ(built.error()[0].reactors[1], id(1));
		EXPECT_EQ(built.error()[0].what, WhatOf { ReactorFn::of(&glow) });
	}

	TEST(ReactorBuildOrder, EmitOfUnregisteredFieldStops) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&glow).emits(&Vitals::incomingHeal);
		const auto built = buildReactorTables(registry, {});
		ASSERT_FALSE(built.has_value());
		ASSERT_EQ(built.error().size(), 1uz);
		EXPECT_EQ(built.error()[0].kind, Kind::eUnknownMessage);
		ASSERT_EQ(built.error()[0].reactors.size(), 1uz);
		EXPECT_EQ(built.error()[0].reactors[0], id(0));
		EXPECT_EQ(built.error()[0].what, WhatOf { acs::ComponentTag::of<Vitals>() });
	}

	TEST(ReactorBuildOrder, FeedbackWithoutEmitStops) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&glow).feedback();
		const auto built = buildReactorTables(registry, {});
		ASSERT_FALSE(built.has_value());
		ASSERT_EQ(built.error().size(), 1uz);
		EXPECT_EQ(built.error()[0].kind, Kind::eFeedbackWithoutEmit);
		ASSERT_EQ(built.error()[0].reactors.size(), 1uz);
		EXPECT_EQ(built.error()[0].reactors[0], id(0));
		EXPECT_TRUE(std::holds_alternative<std::monostate>(built.error()[0].what));
	}

	TEST(ReactorBuildOrder, OrderIndependentOfRegistrationWhereConstrained) {
		auto perm = Array<int, 3> { 0, 1, 2 };
		do {
			auto table = MessageTable {};
			auto registry = ReactorRegistry { table };
			auto index = Array<u16, 3> {};
			for (u16 slot = 0u; slot < 3u; ++slot) {
				index[perm[slot]] = slot;
				switch (perm[slot]) {
					case 0: registry.registerReactor(&applyShield); break;
					case 1: registry.registerReactor(&takeDamage); break;
					default: registry.registerReactor(&checkDeath).wakeOn<Vitals>(); break;
				}
			}
			const auto built = buildReactorTables(registry, {});
			ASSERT_TRUE(built.has_value());
			EXPECT_LT(positionOf(*built, id(index[0])), positionOf(*built, id(index[1])));
			EXPECT_LT(positionOf(*built, id(index[1])), positionOf(*built, id(index[2])));
		} while (std::next_permutation(perm.begin(), perm.end()));
	}

	/**/

	namespace {
		void applyShield(ref<Inbox<Vitals::Damage>>, ref<Shield>) {}

		void takeDamage(ref<const Inbox<Vitals::Damage>>, ref<Vitals>) {}

		void clampHealth(ref<Vitals>) {}

		void healAgain(ref<Vitals>) {}

		void checkDeath(ref<const Vitals>, const Target) {}

		void drainMana(ref<Mana>) {}

		void grantMana(ref<Mana>) {}

		void glow(ref<Aura>) {}

		void fizzle(ref<Spark>) {}

		void writesXReadsY(ref<Shield>, ref<const Mana>) {}

		void writesYReadsX(ref<Mana>, ref<const Shield>) {}

		void notRegistered(ref<Aura>) {}

		u16 positionOf(ref<const ReactorTables> tables_, const ReactorId id_) {
			for (const auto& row : tables_.rows) {
				if (row.id == id_) {
					return row.position;
				}
			}
			return 0xffffu;
		}

		u16 levelOf(ref<const ReactorTables> tables_, const ReactorId id_) {
			for (const auto& row : tables_.rows) {
				if (row.id == id_) {
					return row.level;
				}
			}
			return 0xffffu;
		}
	}
}
