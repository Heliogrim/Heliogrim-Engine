#include "pch.h"

/**/

import Engine.ACS;
import Engine.ACS.Reactor;
import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;
namespace acs = hg::engine::acs;

namespace Acs {
	namespace {
		struct Vitals {
			struct Damage :
				Message<Vitals> {
				s32 amount;
			};

			s32 health;
		};

		struct Life {
			struct Died :
				Message<Vitals> {
				s32 by;
			};

			struct Born :
				Message<Vitals> {
				s32 at;
			};
		};

		struct Shield {
			s32 points;
		};

		struct Bleeding {};

		struct Dead {};

		void applyShield(ref<Inbox<Vitals::Damage>> damage_, ref<Shield> shield_);

		void applyArmour(ref<Shield>);

		void checkDeath(ref<const Vitals>, const Target);

		void bleed(ref<Vitals>);
	}

	TEST(ReactorRegistry, DeclCarriesSignatureAndSettings) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&applyShield).before(&applyArmour);
		registry.registerReactor(&checkDeath).wakeOn<Vitals>().emits<Life::Died>();
		registry.registerReactor(&bleed).require<Bleeding>().exclude<Dead>().maxDt(0.25F).mount(ReactorStage::ePrePhysics);

		const auto decls = registry.decls();
		ASSERT_EQ(decls.size(), 3uz);
		ASSERT_EQ(decls[0].before.size(), 1uz);
		EXPECT_EQ(decls[0].before[0], ReactorFn::of(&applyArmour));
		EXPECT_EQ(decls[0].fn, ReactorFn::of(&applyShield));
		ASSERT_EQ(decls[0].params.size(), 2uz);
		EXPECT_EQ(decls[0].params[0].kind, ParamKind::eInbox);
		EXPECT_EQ(decls[0].params[1].kind, ParamKind::eComponent);
		ASSERT_EQ(decls[1].wakeOn.size(), 1uz);
		EXPECT_EQ(decls[1].wakeOn[0], acs::ComponentTag::of<Vitals>());
		EXPECT_EQ(decls[1].emits.size(), 1uz);
		EXPECT_FALSE(decls[1].emits[0].feedback);
		EXPECT_EQ(decls[2].require.size(), 1uz);
		EXPECT_EQ(decls[2].exclude.size(), 1uz);
		ASSERT_TRUE(decls[2].maxDt.has_value());
		EXPECT_EQ(*decls[2].maxDt, 0.25F);
		EXPECT_EQ(decls[2].mounts, 1u);
	}

	TEST(ReactorRegistry, FeedbackMarksLastEmit) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&checkDeath).emits<Life::Died>().emits<Life::Born>().feedback();

		const auto& emits = registry.decls()[0].emits;
		ASSERT_EQ(emits.size(), 2uz);
		EXPECT_FALSE(emits[0].feedback);
		EXPECT_TRUE(emits[1].feedback);
	}

	TEST(ReactorRegistry, FeedbackWithoutEmitIsRecorded) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&checkDeath).feedback();
		registry.registerReactor(&bleed).emits<Life::Died>().feedback();
		EXPECT_TRUE(registry.decls()[0].feedbackWithoutEmit);
		EXPECT_FALSE(registry.decls()[1].feedbackWithoutEmit);
	}

	TEST(ReactorRegistry, EmitRegistersMessage) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		EXPECT_FALSE(registry.messages().find<Life::Died>().has_value());
		registry.registerReactor(&checkDeath).emits<Life::Died>();
		EXPECT_TRUE(registry.messages().find<Life::Died>().has_value());
	}

	TEST(ReactorRegistry, UnregisteredFieldIsStoredAsKey) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&checkDeath).emits(&Shield::points);
		const auto& emit = registry.decls()[0].emits[0];
		EXPECT_TRUE(emit.member.component.anchor != nullptr or emit.member.message.anchor != nullptr);
		EXPECT_EQ(emit.member, MessageTable::keyOf(&Shield::points));
	}

	TEST(ReactorRegistry, BuilderSurvivesGrowth) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		auto& first = registry.registerReactor(&checkDeath);
		for (auto i = 0; i < 1'000; ++i) {
			registry.registerReactor(&bleed);
		}
		first.maxDt(0.5F);
		ASSERT_TRUE(registry.decls()[0].maxDt.has_value());
		EXPECT_EQ(*registry.decls()[0].maxDt, 0.5F);
	}

	TEST(ReactorRegistry, WhereIsTheCallSite) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		const auto line = __LINE__ + 1;
		registry.registerReactor(&checkDeath);
		EXPECT_EQ(registry.decls()[0].where.line(), static_cast<u32>(line));
	}

	/**/

	namespace {
		void applyShield(ref<Inbox<Vitals::Damage>> damage_, ref<Shield> shield_) {}

		void applyArmour(ref<Shield>) {}

		void checkDeath(ref<const Vitals>, const Target) {}

		void bleed(ref<Vitals>) {}
	}
}
