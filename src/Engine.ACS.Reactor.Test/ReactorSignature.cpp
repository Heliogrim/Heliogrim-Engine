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

		struct Shield {
			s32 points;
		};

		struct Engine {
			s32 rpm;
		};

		struct Wheel {
			s32 spin;
		};

		void applyShield(ref<Inbox<Vitals::Damage>> damage_, ref<Shield> shield_);

		void checkDeath(ref<const Vitals>, const Target);

		void spin(Each<Wheel>, ref<const Engine>);

		static_assert(std::same_as<Vitals::Damage::component_type, Vitals>);
	}

	TEST(ReactorSignature, SetsFromSignature) {
		using A = ReactorSignature<decltype(&applyShield)>;
		static_assert(A::params.size() == 2);
		EXPECT_EQ(A::params[0].kind, ParamKind::eInbox);
		EXPECT_TRUE(A::params[0].isMutable);
		EXPECT_EQ(A::params[0].message, acs::MessageTag::of<Vitals::Damage>());
		EXPECT_EQ(A::params[0].component, acs::ComponentTag::of<Vitals>());
		EXPECT_EQ(A::params[1].kind, ParamKind::eComponent);
		EXPECT_EQ(A::params[1].component, acs::ComponentTag::of<Shield>());
		EXPECT_TRUE(A::params[1].isMutable);
		EXPECT_EQ(A::params[1].component, acs::ComponentTag::of<Shield>());

		using B = ReactorSignature<decltype(&checkDeath)>;
		static_assert(B::params.size() == 2);
		EXPECT_EQ(B::params[0].kind, ParamKind::eComponent);
		EXPECT_FALSE(B::params[0].isMutable);
		EXPECT_EQ(B::params[0].component, acs::ComponentTag::of<Vitals>());
		EXPECT_EQ(B::params[1].kind, ParamKind::eSelf);
		EXPECT_EQ(B::params[1].component, acs::ComponentTag {});
		EXPECT_FALSE(B::params[1].isMutable);

		using C = ReactorSignature<decltype(&spin)>;
		static_assert(C::params.size() == 2);
		EXPECT_EQ(C::params[0].kind, ParamKind::eEach);
		EXPECT_TRUE(C::params[0].isMutable);
		EXPECT_EQ(C::params[0].component, acs::ComponentTag::of<Wheel>());
		EXPECT_EQ(C::params[1].kind, ParamKind::eComponent);
		EXPECT_FALSE(C::params[1].isMutable);
		EXPECT_EQ(C::invoke, nullptr);
	}

	TEST(ReactorSignature, InvokeCallsPlainFunction) {
		auto shield = Shield { 20 };
		Vitals::Damage damage[2] { { {}, 12 }, { {}, 15 } };
		auto inbox = Inbox<Vitals::Damage> { std::span<Vitals::Damage> { damage } };

		ptr<void> args[2] { &inbox, &shield };
		using A = ReactorSignature<decltype(&applyShield)>;
		ASSERT_NE(A::invoke, nullptr);
		A::invoke(ReactorFn::of(&applyShield), args);

		EXPECT_EQ(shield.points, 0);
		EXPECT_EQ(damage[0].amount, 0);
		EXPECT_EQ(damage[1].amount, 7);
	}

	/**/

	namespace {
		void applyShield(ref<Inbox<Vitals::Damage>> damage_, ref<Shield> shield_) {
			for (auto& d : damage_) {
				const auto absorbed = d.amount < shield_.points ? d.amount : shield_.points;
				shield_.points -= absorbed;
				d.amount -= absorbed;
			}
		}

		void checkDeath(ref<const Vitals>, const Target) {}
	}
}
