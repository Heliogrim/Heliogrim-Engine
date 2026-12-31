#pragma once

#include <Engine.Serialization/Access/__fwd.hpp>

#include "CachedActorPointer.hpp"
#include "LogicComponent.hpp"
#include "../Change/ChangeKind.hpp"
#include "../Change/StoredNumber.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import std;
#endif

namespace hg::engine::acs {
	class NumberStore;
	class RelocationTable;
}

namespace hg {
	/**
	 * Forward Declaration
	 */
	class Actor;
	class ActorClass;

	// Question: Do we still need the HierarchyComponent do be available, or should we fuse it with the SceneComponent?
	class HierarchyComponent :
		public InheritMeta<HierarchyComponent, LogicComponent> {
	public:
		ACCESS_LAYOUT
		ACCESS_STRUCTURE

		// Re-stamps owner and parent after an archetype slot moved.
		friend class ::hg::ActorClass;
		// Binds `_numbers`.
		friend class ::hg::engine::acs::NumberStore;

	public:
		using this_type = HierarchyComponent;
		using underlying_type = LogicComponent;

		constexpr static ComponentTypeId typeId { "HierarchyComponent"_typeId };

	public:
		HierarchyComponent(
			mref<ComponentGuid> guid_,
			mref<ComponentTypeId> typeId_,
			mref<CachedActorPointer> owner_,
			mref<ptr<HierarchyComponent>> parent_
		);

		HierarchyComponent(mref<ComponentGuid> guid_, mref<CachedActorPointer> owner_, mref<ptr<HierarchyComponent>> parent_);

		HierarchyComponent(mref<HierarchyComponent> other_) noexcept = default;

		HierarchyComponent(cref<HierarchyComponent>) = delete;

		~HierarchyComponent() override = default;

	private:
		CachedActorPointer _owner;

	public:
		[[nodiscard]] ptr<Actor> getOwner() const noexcept;

	private:
		ptr<HierarchyComponent> _parent;

	public:
		[[nodiscard]] ptr<Actor> getRootActor() const noexcept;

		[[nodiscard]] ptr<HierarchyComponent> getRootComponent() const noexcept;

		[[nodiscard]] ptr<HierarchyComponent> getParentComponent() const noexcept;

		/**
		 * Remaps owner and parent through `table_`; pointers that did not move stay as they are.
		 */
		void relocate(ref<const engine::acs::RelocationTable> table_) noexcept;

	private:
		math::Bounding _boundaries;

	public:
		[[nodiscard]] cref<math::Bounding> getBoundaries() const noexcept;

	private:
		Transform _localTransform;
		// Place in the store of its domain; nullptr while the actor has no key.
		ptr<engine::acs::StoredNumber> _numbers = nullptr;

	public:
		/** With the actor in a universe, call this or any setter here (`teleportTo`, `mark` too) only from a stage
		 *	that declares a write of `Registry`; otherwise readers can miss the change. */
		void setLocalTransform(ref<const Transform> next_) noexcept;

		/** Moves many components at once, one value each. Components in memory order are cheapest. */
		static void setLocalTransforms(
			const std::span<const ptr<HierarchyComponent>> components_,
			const std::span<const Transform> next_
		) noexcept;

		/**
		 * Places this component at the given pose, which is expressed in the outer (universe) space.
		 *
		 * @details Contract: afterwards `getUniverseLocation()` and `getUniverseRotator()` yield the provided pose.
		 *	For a component without parent the pose is stored as is. For a child, the local transform is derived
		 *	by undoing the parent's universe transform, so it depends on the parent's location, rotation and scale.
		 *
		 * @param outerLocation_ The desired location in universe space.
		 * @param outerRotator_ The desired rotation in universe space.
		 */
		void setRelativeLocationAndRotator(mref<math::Location> outerLocation_, mref<math::Rotator> outerRotator_) noexcept;

		/** Moves the component without motion between the old and the new place. Always recorded. */
		void teleportTo(ref<const Transform> next_) noexcept;

		[[nodiscard]] cref<Transform> getLocalTransform() const noexcept;

		[[nodiscard]] engine::acs::StoredNumber transformChanged() const noexcept;

		[[nodiscard]] engine::acs::StoredNumber valueChanged() const noexcept;

		/**
		 * Universe space pose of this component, derived from the whole parent chain.
		 */
		struct UniverseTransform {
			math::Location location;
			math::Rotator rotator;
			math::fmat4 matrix;
		};

		/**
		 * Walks the parent chain once and returns location, rotator and matrix together.
		 *
		 * @details Prefer this over calling the individual getters in a row, as each of them is a full chain walk.
		 */
		[[nodiscard]] UniverseTransform getUniverseTransform() const noexcept;

		[[nodiscard]] math::Location getUniverseLocation() const noexcept;

		[[nodiscard]] math::Rotator getUniverseRotator() const noexcept;

		[[nodiscard]] math::fmat4 getUniverseMatrix() const noexcept;

	protected:
		/** Records a change of that kind; nothing without a place. */
		template <engine::acs::ChangeKind Kind_>
		void mark() noexcept;
	};

	static_assert(sizeof(HierarchyComponent) <= 192uLL);
}
