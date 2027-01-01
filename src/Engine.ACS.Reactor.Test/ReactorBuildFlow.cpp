#include "pch.h"

/**/

import Engine.ACS;
import Engine.ACS.Reactor;
import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;

namespace Acs {
	namespace {
		struct Vitals {
			s32 health;
		};

		struct Life {
			struct Died :
				Message<Life> {};
		};

		struct Score {
		public:
			struct Add :
				Message<Score> {
				s32 amount;
			};

		public:
			s32 total;
		};

		struct Deal {
			struct Offer :
				Message<Deal> {};

			struct Reply :
				Message<Deal> {};
		};

		struct Mana {
		public:
			s32 value;

		public:
			void add(s32) {}
		};

		struct Echo {
			struct Ping :
				Message<Echo> {};
		};

		void checkDeath(ref<const Vitals>, const Target);

		void onDeath(ref<const Inbox<Life::Died>>);

		void addScore(ref<const Inbox<Score::Add>>);

		void request(ref<const Inbox<Deal::Reply>>);

		void answer(ref<const Inbox<Deal::Offer>>);

		void drainMana(ref<const Vitals>);

		void manaWatcher(ref<const Mana>);

		void echo(ref<const Inbox<Echo::Ping>>);

		void lonelyInbox(ref<const Inbox<Echo::Ping>>);

		void look(ref<const Vitals>);

		void poke(ref<Vitals>);

		using Kind = ReactorBuildError::Kind;

		constexpr auto id(const u16 i_) {
			return ReactorId { i_ };
		}
	}

	TEST(ReactorBuildFlow, ChainGivesBound) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&checkDeath).wakeOn<Vitals>().emits<Life::Died>();
		registry.registerReactor(&onDeath).emits<Score::Add>();
		registry.registerReactor(&addScore);
		const auto built = buildReactorTables(registry, {});
		ASSERT_TRUE(built.has_value());
		EXPECT_EQ(built->microCycleBound, 3u);
		EXPECT_FALSE(built->hasFeedback);
		const auto died = built->consumers.find(*table.find<Life::Died>());
		ASSERT_NE(died, built->consumers.end());
		ASSERT_EQ(died->second.count, 1u);
		EXPECT_EQ(built->consumerList[died->second.begin], id(1));
	}

	TEST(ReactorBuildFlow, NoEmitsBoundIsOne) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&checkDeath).wakeOn<Vitals>();
		registry.registerReactor(&look).wakeOn<Vitals>();
		registry.registerReactor(&manaWatcher).wakeOn<Mana>();
		const auto built = buildReactorTables(registry, {});
		ASSERT_TRUE(built.has_value());
		EXPECT_EQ(built->microCycleBound, 1u);
		EXPECT_FALSE(built->hasFeedback);
	}

	TEST(ReactorBuildFlow, UnmarkedCycleStops) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&request).emits<Deal::Offer>();
		registry.registerReactor(&answer).emits<Deal::Reply>();
		const auto built = buildReactorTables(registry, {});
		ASSERT_FALSE(built.has_value());
		ASSERT_EQ(built.error().size(), 1uz);
		EXPECT_EQ(built.error()[0].kind, Kind::eFlowCycle);
		ASSERT_EQ(built.error()[0].reactors.size(), 2uz);
		EXPECT_EQ(built.error()[0].reactors[0], id(0));
		EXPECT_EQ(built.error()[0].reactors[1], id(1));
		EXPECT_TRUE(std::holds_alternative<std::monostate>(built.error()[0].what));
	}

	TEST(ReactorBuildFlow, FeedbackMarkAllows) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&request).emits<Deal::Offer>();
		registry.registerReactor(&answer).emits<Deal::Reply>().feedback();
		const auto built = buildReactorTables(registry, {});
		ASSERT_TRUE(built.has_value());
		EXPECT_TRUE(built->hasFeedback);
		EXPECT_EQ(built->microCycleBound, 2u);
	}

	TEST(ReactorBuildFlow, AppliedEmitWakesWatcher) {
		auto table = MessageTable {};
		(void)table.registerApplied<&Mana::add>();
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&drainMana).wakeOn<Vitals>().emits(&Mana::add);
		registry.registerReactor(&manaWatcher).wakeOn<Mana>();
		const auto built = buildReactorTables(registry, {});
		ASSERT_TRUE(built.has_value());
		EXPECT_EQ(built->microCycleBound, 2u);
		EXPECT_FALSE(built->hasFeedback);
		const auto watched = built->watchers.find(table.info(*table.find(&Mana::add)).component);
		ASSERT_NE(watched, built->watchers.end());
		ASSERT_EQ(watched->second.count, 1u);
		EXPECT_EQ(built->watcherList[watched->second.begin], id(1));
	}

	TEST(ReactorBuildFlow, SelfLoopNeedsMark) {
		{
			auto table = MessageTable {};
			auto registry = ReactorRegistry { table };
			registry.registerReactor(&echo).emits<Echo::Ping>();
			const auto built = buildReactorTables(registry, {});
			ASSERT_FALSE(built.has_value());
			ASSERT_EQ(built.error().size(), 1uz);
			EXPECT_EQ(built.error()[0].kind, Kind::eFlowCycle);
			ASSERT_EQ(built.error()[0].reactors.size(), 1uz);
			EXPECT_EQ(built.error()[0].reactors[0], id(0));
			EXPECT_TRUE(std::holds_alternative<std::monostate>(built.error()[0].what));
		}
		{
			auto table = MessageTable {};
			auto registry = ReactorRegistry { table };
			registry.registerReactor(&echo).emits<Echo::Ping>().feedback();
			const auto built = buildReactorTables(registry, {});
			ASSERT_TRUE(built.has_value());
			EXPECT_TRUE(built->hasFeedback);
			EXPECT_EQ(built->microCycleBound, 1u);
		}
	}

	TEST(ReactorBuildFlow, NeverWokenListed) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&look);
		registry.registerReactor(&poke);
		registry.registerReactor(&checkDeath).wakeOn<Vitals>();
		const auto built = buildReactorTables(registry, {});
		ASSERT_TRUE(built.has_value());
		ASSERT_EQ(built->neverWoken.size(), 2uz);
		EXPECT_EQ(built->neverWoken[0], id(0));
		EXPECT_EQ(built->neverWoken[1], id(1));
	}
}

namespace Acs {
	TEST(ReactorBuildFlow, UnsentInboxIsWoken) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&lonelyInbox);
		const auto built = buildReactorTables(registry, {});
		ASSERT_TRUE(built.has_value());
		EXPECT_TRUE(built->neverWoken.empty());
	}

	/**/

	namespace {
		void checkDeath(ref<const Vitals>, const Target) {}

		void onDeath(ref<const Inbox<Life::Died>>) {}

		void addScore(ref<const Inbox<Score::Add>>) {}

		void request(ref<const Inbox<Deal::Reply>>) {}

		void answer(ref<const Inbox<Deal::Offer>>) {}

		void drainMana(ref<const Vitals>) {}

		void manaWatcher(ref<const Mana>) {}

		void echo(ref<const Inbox<Echo::Ping>>) {}

		void lonelyInbox(ref<const Inbox<Echo::Ping>>) {}

		void look(ref<const Vitals>) {}

		void poke(ref<Vitals>) {}
	}
}