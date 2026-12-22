#pragma once

#include <Engine.ACS/Actor/ActorInitializer.hpp>

#include "RefTraits.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflect;
import Engine.Serialization;
#endif

namespace hg::engine::serialization {
	struct ActorFnSet {
		std::function<void(cref<Actor>, mref<StructScopedSlot>)> serialize;

		std::function<ptr<Actor>(
			cref<RecordScopedSlot>,
			nmpt<acs::Registry>
		)> deserialize;

		// `nullptr` without refs; else the name of the first ref whose target is gone.
		Opt<String> (*findDanglingRef)(ref<const Actor> actor_) = nullptr;
	};

	struct ComponentFnSet {
		std::function<void(cref<LogicComponent>, mref<StructScopedSlot>)> serialize;

		std::function<VolatileComponent<>(
			cref<RecordScopedSlot>,
			nmpt<acs::Registry>,
			ref<Actor>,
			nmpt<HierarchyComponent>
		)> deserialize;

		Opt<String> (*findDanglingRef)(ref<const LogicComponent> component_) = nullptr;
	};
}

namespace hg::engine::serialization {
	class FnSets {
	public:
		using this_type = FnSets;

	protected:
		DenseMap<type_id, serialization::ActorFnSet> _actorStructuredSchemes;
		DenseMap<type_id, serialization::ComponentFnSet> _componentStructuredSchemes;

	public:
		void addActorScheme(const type_id typeId_, mref<serialization::ActorFnSet> fnSet_) {
			_actorStructuredSchemes.insert_or_assign(typeId_, ::hg::move(fnSet_));
		}

		template <class ActorType_>
		void addActorScheme() {
			using record_type = serialization::RecordScopedSlot;
			using struct_type = serialization::StructScopedSlot;

			constexpr type_id typeId = ActorType_::typeId;
			_actorStructuredSchemes.insert_or_assign(
				typeId,
				serialization::ActorFnSet {
					.serialize = [](cref<Actor> actor_, mref<struct_type> slot_) -> void {
						::hg::assertd(IsType<ActorType_>(actor_));
						if constexpr (acs::needs_resolve_v<ActorType_>) {
							acs::write_structured_refs<ActorType_>(static_cast<cref<ActorType_>>(actor_), slot_);
						}
						serialization::access::Structure<ActorType_>::serialize(
							static_cast<cref<ActorType_>>(actor_),
							std::move(slot_)
						);
					},
					.deserialize = [](cref<record_type> slot_, nmpt<acs::Registry> allocator_) -> ptr<Actor> {
						return serialization::access::Structure<ActorType_>::deserialize(slot_, allocator_);
					},
					.findDanglingRef = acs::dangling_ref_fn<ActorType_, Actor>()
				}
			);
		}

		[[nodiscard]] decltype(auto) getActorScheme(const type_id typeId_) const noexcept {
			const auto it = _actorStructuredSchemes.find(typeId_);
			return it != _actorStructuredSchemes.cend() ? Some(it->second) : None;
		}

		template <class ActorType_>
		[[nodiscard]] decltype(auto) getActorScheme() const noexcept {
			constexpr type_id typeId = ActorType_::typeId;
			return getActorScheme(typeId);
		}

		void addComponentScheme(const type_id typeId_, mref<serialization::ComponentFnSet> fnSet_) {
			_componentStructuredSchemes.insert_or_assign(typeId_, ::hg::move(fnSet_));
		}

		template <class ComponentType_>
		void addComponentScheme() {
			using record_type = serialization::RecordScopedSlot;
			using struct_type = serialization::StructScopedSlot;

			constexpr type_id typeId = ComponentType_::typeId;
			_componentStructuredSchemes.insert_or_assign(
				typeId,
				serialization::ComponentFnSet {
					.serialize = [](cref<LogicComponent> component_, mref<struct_type> slot_) -> void {
						::hg::assertd(IsType<ComponentType_>(component_));
						if constexpr (acs::needs_resolve_v<ComponentType_>) {
							acs::write_structured_refs<ComponentType_>(static_cast<cref<ComponentType_>>(component_), slot_);
						}
						serialization::access::Structure<ComponentType_>::serialize(
							static_cast<cref<ComponentType_>>(component_),
							std::move(slot_)
						);
					},
					.deserialize = [](
						cref<record_type> slot_,
						nmpt<acs::Registry> allocator_,
						ref<Actor> owner_,
						nmpt<HierarchyComponent> maybeParent_
					) -> VolatileComponent<> {
						return serialization::access::Structure<ComponentType_>::deserialize(
							slot_,
							allocator_,
							owner_,
							maybeParent_
						);
					},
					.findDanglingRef = acs::dangling_ref_fn<ComponentType_, LogicComponent>()
				}
			);
		}

		[[nodiscard]] decltype(auto) getComponentScheme(const type_id typeId_) const noexcept {
			const auto it = _componentStructuredSchemes.find(typeId_);
			return it != _componentStructuredSchemes.cend() ? Some(it->second) : None;
		}

		template <class ComponentType_>
		[[nodiscard]] decltype(auto) getComponentScheme() const noexcept {
			constexpr type_id typeId = ComponentType_::typeId;
			return getComponentScheme(typeId);
		}
	};
}
