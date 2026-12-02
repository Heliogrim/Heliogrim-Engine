#pragma once

#include <Engine.ACS/Archetype/ArchetypeLayout.inl.hpp>

#if not defined(HG_MODULE_INTERFACE_UNIT)
import std;
import Engine.ACS;
#endif

namespace ReactorTest {
	using namespace ::hg::engine::acs;
	using namespace ::hg;

	/* InheritMeta gives each its own metaclass: getMetaClass() of a plain HierarchyComponent subclass reports HierarchyComponent, and the exact walk never matches. */

	struct Vitals : InheritMeta<Vitals, HierarchyComponent> {
	public:
		using this_type = Vitals;
		using underlying_type = HierarchyComponent;

		constexpr static ComponentTypeId typeId { "ReactorVitals"_typeId };

		struct Damage {
			using component_type = Vitals;

			s32 amount;
		};

		template <typename... Args_> requires (sizeof...(Args_) >= 3uz)
		explicit Vitals(Args_&&... args_) :
			InheritMeta(::std::forward<Args_>(args_)...) {}

		s32 health = 10;
		s32 incomingHeal = 0;

		void addHealth(const s32 amount_) {
			health += amount_;
		}
	};

	struct Shield : InheritMeta<Shield, HierarchyComponent> {
	public:
		using this_type = Shield;
		using underlying_type = HierarchyComponent;

		constexpr static ComponentTypeId typeId { "ReactorShield"_typeId };

		template <typename... Args_> requires (sizeof...(Args_) >= 3uz)
		explicit Shield(Args_&&... args_) :
			InheritMeta(::std::forward<Args_>(args_)...) {}

		s32 absorbed = 0;

		void absorb(const s32 amount_) {
			absorbed += amount_;
		}
	};

	/* Vitals and Shield. */
	class ShieldedActor :
		public InheritArchetype<ShieldedActor, Actor> {
	public:
		using this_type = ShieldedActor;
		constexpr static type_id typeId { "ReactorShieldedActor"_typeId };

		using layout = ActorLayout<Slot<"vitals", Vitals, Children<Slot<"shield", Shield>>>>;

	public:
		explicit ShieldedActor(const ref<const ActorInitializer> initializer_);
	};

	/* Vitals only. */
	class PlainActor :
		public InheritArchetype<PlainActor, Actor> {
	public:
		using this_type = PlainActor;
		constexpr static type_id typeId { "ReactorPlainActor"_typeId };

		using layout = ActorLayout<Slot<"vitals", Vitals>>;

	public:
		explicit PlainActor(const ref<const ActorInitializer> initializer_);
	};
}

#define HELIOGRIM_REACTOR_LAYOUT(Type_, ...) template <> class hg::engine::serialization::access::Layout<ReactorTest::Type_> { public: constexpr static std::array fields { __VA_ARGS__ }; };

HELIOGRIM_REACTOR_LAYOUT(
	Vitals,
	HG_LAYOUT_RAW(ReactorTest::Vitals, health, decltype(ReactorTest::Vitals::health)),
	HG_LAYOUT_RAW(ReactorTest::Vitals, incomingHeal, decltype(ReactorTest::Vitals::incomingHeal))
)

HELIOGRIM_REACTOR_LAYOUT(Shield, HG_LAYOUT_RAW(ReactorTest::Shield, absorbed, decltype(ReactorTest::Shield::absorbed)))

#undef HELIOGRIM_REACTOR_LAYOUT
