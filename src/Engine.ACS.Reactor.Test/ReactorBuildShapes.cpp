#include "pch.h"

/**/

import Engine.ACS;
import Engine.ACS.Reactor;
import Engine.Common;

using namespace hg::engine::acs;
using namespace hg;
using WhatOf = decltype(ReactorBuildError::what);

namespace Acs::BuildShapes {
	struct Wheel {
		s32 spin;
	};
}

// Each is only declared; remove this specialization once Each is defined (later plan 7).
template <>
class hg::engine::acs::Each<Acs::BuildShapes::Wheel> {};

namespace Acs {
	namespace BuildShapes {
		struct Engine {
			s32 rpm;
		};

		struct Vitals {
			s32 health;
		};

		struct Shield {
			s32 absorbed;
		};

		struct Dead {};

		struct Typo {};

		struct Damage {
			using component_type = Vitals;
		};

		void applyShield(ref<Inbox<Damage>>, ref<Shield>);

		void logDamage(ref<const Inbox<Damage>>);

		void spin(Each<Wheel>, ref<const Engine>);

		void turn(ref<Wheel>);

		void takeDamage(ref<Vitals>);

		using Kind = ReactorBuildError::Kind;

		// Never dereferenced: aligned fake ids stand in for ActorClass addresses.
		constexpr auto fakeClass = [](const std::uintptr_t id_) { return reinterpret_cast<ptr<const ::hg::ActorClass>>(id_ * 16uz); };
		const auto carId = fakeClass(1uz);
		const auto soldierId = fakeClass(2uz);
		const auto crateId = fakeClass(3uz);

		template <typename T_>
		constexpr auto tag = ::hg::engine::acs::ComponentTag::of<T_>();

		const auto carEntries = std::array {
			ShapeEntry { tag<Engine>, 0u, 0u },
			ShapeEntry { tag<Wheel>, 16u, 0u },
			ShapeEntry { tag<Wheel>, 32u, 1u },
			ShapeEntry { tag<Wheel>, 48u, 2u },
			ShapeEntry { tag<Wheel>, 64u, 3u },
			ShapeEntry { tag<Vitals>, 80u, 0u }
		};
		const auto soldierEntries = std::array { ShapeEntry { tag<Vitals>, 0u, 0u }, ShapeEntry { tag<Shield>, 16u, 0u } };
		const auto crateEntries = std::array { ShapeEntry { tag<Vitals>, 0u, 0u } };

		const auto car = ShapeDesc { carId, carEntries };
		const auto soldier = ShapeDesc { soldierId, soldierEntries };
		const auto crate = ShapeDesc { crateId, crateEntries };

		[[nodiscard]] Vector<ShapeBinding> boundTo(ref<const ReactorTables> t_, const ptr<const ::hg::ActorClass> shape_);
	}

	using namespace BuildShapes;

	TEST(ReactorBuildShapes, BindsOnlyMatchingShapes) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&applyShield);
		const auto shapes = std::array { car, soldier, crate };
		const auto built = buildReactorTables(registry, shapes);
		ASSERT_TRUE(built.has_value());
		ASSERT_EQ(built->bindings.size(), 1uz);
		const auto& binding = built->bindings[0];
		EXPECT_EQ(binding.shape, soldierId);
		ASSERT_EQ(binding.slots.count, 2u);
		EXPECT_EQ(built->slotList[binding.slots.begin].count, 0u);
		EXPECT_EQ(built->slotList[binding.slots.begin + 1u].firstOffset, 16u);
		EXPECT_EQ(built->slotList[binding.slots.begin + 1u].count, 1u);
		EXPECT_EQ(built->shapeBindings.at(carId).count, 0u);
		EXPECT_EQ(boundTo(*built, soldierId).size(), 1uz);
	}

	TEST(ReactorBuildShapes, InboxComponentCountsForMatch) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&logDamage);
		const auto shapes = std::array { car, soldier, crate };
		const auto built = buildReactorTables(registry, shapes);
		ASSERT_TRUE(built.has_value());
		ASSERT_EQ(built->bindings.size(), 3uz);
		EXPECT_EQ(built->bindings[0].shape, carId);
		EXPECT_EQ(built->bindings[1].shape, soldierId);
		EXPECT_EQ(built->bindings[2].shape, crateId);
		EXPECT_TRUE(built->offsetList.empty());
	}

	TEST(ReactorBuildShapes, EachGetsAllOffsets) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&spin);
		const auto shapes = std::array { car, soldier, crate };
		const auto built = buildReactorTables(registry, shapes);
		ASSERT_TRUE(built.has_value());
		ASSERT_EQ(built->bindings.size(), 1uz);
		const auto& slots = built->bindings[0].slots;
		ASSERT_EQ(slots.count, 2u);
		const auto each = built->slotList[slots.begin];
		EXPECT_EQ(each.count, 4u);
		EXPECT_EQ(built->offsetList[each.firstOffset], 16u);
		EXPECT_EQ(built->offsetList[each.firstOffset + 3u], 64u);
		EXPECT_EQ(built->offsetList.size(), 4uz);
		EXPECT_EQ(built->slotList[slots.begin + 1u].firstOffset, 0u);
		EXPECT_EQ(built->slotList[slots.begin + 1u].count, 1u);
	}

	TEST(ReactorBuildShapes, PlainOnRepeatedIsAStop) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&turn);
		const auto shapes = std::array { car, soldier };
		const auto built = buildReactorTables(registry, shapes);
		ASSERT_FALSE(built.has_value());
		ASSERT_EQ(built.error().size(), 1uz);
		const auto& error = built.error()[0];
		EXPECT_EQ(error.kind, Kind::eAmbiguousComponent);
		EXPECT_EQ(error.reactors, Vector<ReactorId> { ReactorId { 0u } });
		EXPECT_EQ(error.shape, carId);
		EXPECT_EQ(error.what, WhatOf { tag<Wheel> });
	}

	TEST(ReactorBuildShapes, FixedTagResolvedPerShape) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&takeDamage).require<Shield>();
		const auto shapes = std::array { car, soldier, crate };
		const auto built = buildReactorTables(registry, shapes);
		ASSERT_TRUE(built.has_value());
		ASSERT_EQ(built->bindings.size(), 1uz);
		EXPECT_EQ(built->bindings[0].shape, soldierId);
		EXPECT_EQ(built->requireFlags[0].count, 0u);
	}

	TEST(ReactorBuildShapes, FixedExcludeDropsShape) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&takeDamage).exclude<Shield>();
		const auto shapes = std::array { car, soldier, crate };
		const auto built = buildReactorTables(registry, shapes);
		ASSERT_TRUE(built.has_value());
		ASSERT_EQ(built->bindings.size(), 2uz);
		EXPECT_EQ(built->bindings[0].shape, carId);
		EXPECT_EQ(built->bindings[1].shape, crateId);
	}

	TEST(ReactorBuildShapes, RuntimeFlagGoesToRow) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.flag<Dead>();
		registry.registerReactor(&takeDamage).exclude<Dead>();
		const auto shapes = std::array { car, soldier, crate };
		const auto built = buildReactorTables(registry, shapes);
		ASSERT_TRUE(built.has_value());
		EXPECT_EQ(built->bindings.size(), 3uz);
		const auto range = built->excludeFlags[0];
		ASSERT_EQ(range.count, 1u);
		EXPECT_EQ(built->flagList[range.begin], ::hg::engine::acs::FlagTag::of<Dead>());
		EXPECT_EQ(built->requireFlags[0].count, 0u);
	}

	TEST(ReactorBuildShapes, UnknownTagStops) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&takeDamage).require<Typo>();
		const auto shapes = std::array { car, soldier };
		const auto built = buildReactorTables(registry, shapes);
		ASSERT_FALSE(built.has_value());
		ASSERT_EQ(built.error().size(), 1uz);
		const auto& error = built.error()[0];
		EXPECT_EQ(error.kind, Kind::eUnknownTag);
		EXPECT_EQ(error.reactors, Vector<ReactorId> { ReactorId { 0u } });
		EXPECT_EQ(error.what, WhatOf { ::hg::engine::acs::ComponentTag::of<Typo>() });
		EXPECT_EQ(error.shape, nullptr);
	}

	TEST(ReactorBuildShapes, RebuildAfterShapeChange) {
		auto table = MessageTable {};
		auto registry = ReactorRegistry { table };
		registry.registerReactor(&takeDamage);
		const auto two = std::array { car, soldier };
		const auto three = std::array { car, soldier, crate };
		const auto first = buildReactorTables(registry, two);
		const auto second = buildReactorTables(registry, three);
		ASSERT_TRUE(first.has_value() && second.has_value());
		EXPECT_EQ(first->bindings.size(), 2uz);
		EXPECT_EQ(first->shapeBindings.count(crateId), 0uz);
		EXPECT_EQ(second->bindings.size(), 3uz);
		EXPECT_EQ(second->shapeBindings.at(crateId).count, 1u);
	}

	/**/

	namespace BuildShapes {
		void applyShield(ref<Inbox<Damage>>, ref<Shield>) {}

		void logDamage(ref<const Inbox<Damage>>) {}

		void spin(Each<Wheel>, ref<const Engine>) {}

		void turn(ref<Wheel>) {}

		void takeDamage(ref<Vitals>) {}

		Vector<ShapeBinding> boundTo(ref<const ReactorTables> t_, const ptr<const ::hg::ActorClass> shape_) {
			auto out = Vector<ShapeBinding> {};
			const auto range = t_.shapeBindings.at(shape_);
			for (auto i = range.begin; i < range.begin + range.count; ++i) {
				out.push_back(t_.bindings[t_.shapeBindingList[i]]);
			}
			return out;
		}
	}
}
