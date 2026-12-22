#pragma once

#include <Engine.ACS/ActorModule.hpp>
#include <Engine.ACS/Registry.hpp>
#include <Engine.ACS/Actor/Actor.hpp>
#include <Engine.ACS/Actor/ActorRef.hpp>
#include <Engine.ACS/Archetype/LayoutInfo.hpp>
#include <Engine.ACS/Component/ComponentRef.hpp>
#include <Engine.Serialization/Access/__fwd.hpp>

#include "PendingRefs.hpp"
#include "RefAccess.hpp"
#include "../Archetype/InheritArchetype.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflect;
import Engine.Serialization;
import Engine.Serialization.Structures;
import std;
#endif

namespace hg::engine::acs {
	template <typename Owner_, typename Member_>
	struct StructureRef {
		StringView name;
		Member_ Owner_::* member;
	};

	// An incomplete `StructureRefs` fails the requirement, so types without refs need no specialization.
	template <typename Type_>
	[[nodiscard]] consteval auto holder_refs_of() noexcept {
		if constexpr (requires { engine::serialization::access::StructureRefs<Type_>::refs; }) {
			return engine::serialization::access::StructureRefs<Type_>::refs;

		} else {
			return std::tuple {};
		}
	}

	template <typename Access_>
	struct access_subject {
		using type = void;
	};

	template <typename Type_, typename Scheme_>
	struct access_subject<engine::serialization::access::Structure<Type_, Scheme_>> {
		using type = Type_;
	};

	// An access type either declares `refs` itself or is a `Structure<T>`, whose refs sit in `StructureRefs<T>`.
	template <typename Access_>
	[[nodiscard]] consteval auto structure_refs_of() noexcept {
		if constexpr (requires { Access_::refs; }) {
			return Access_::refs;

		} else { return holder_refs_of<typename access_subject<Access_>::type>(); }
	}

	template <typename Type_>
	inline constexpr bool needs_resolve_v =
		std::tuple_size_v<decltype(refs_of<Type_>())> != 0uLL ||
		std::tuple_size_v<decltype(holder_refs_of<Type_>())> != 0uLL;

	template <typename Archetype_>
	inline constexpr bool archetype_needs_resolve_v = [] {
		using info = LayoutInfo<typename Archetype_::layout, Archetype_>;
		return []<u32... Slots_>(std::integer_sequence<u32, Slots_...>) {
			return (needs_resolve_v<slot_type_t<info, Slots_>> || ...);
		}(std::make_integer_sequence<u32, info::slot_count> {});
	}();

	/**/

	template <typename Type_, typename Member_, typename Refs_>
	[[nodiscard]] constexpr bool lists_member(ref<const Refs_> refs_, Member_ Type_::* const member_) noexcept {
		return std::apply(
			[member_](const auto&... own_) {
				return ([member_, &own_] {
					if constexpr (requires { static_cast<Member_ Type_::*>(own_.member); }) {
						return static_cast<Member_ Type_::*>(own_.member) == member_;

					} else {
						return false;
					}
				}() || ...);
			},
			refs_
		);
	}

	template <typename Type_, typename... Bases_>
	[[nodiscard]] constexpr bool lists_refs_of_bases(const ptr<reflect::__type_list<Bases_...>>) noexcept {
		return ([] {
			return std::apply(
				[](const auto&... base_) {
					return ([&base_] {
						return [&base_]<typename Member_, typename Owner_>(Member_ Owner_::* const member_) {
							return lists_member<Type_, Member_>(holder_refs_of<Type_>(), static_cast<Member_ Type_::*>(member_));
						}(base_.member);
					}() && ...);
				},
				holder_refs_of<Bases_>()
			);
		}() && ...);
	}

	template <typename Type_>
	[[nodiscard]] constexpr bool lists_base_refs() noexcept {
		if constexpr (requires { typename Type_::__inherit_types; }) {
			return lists_refs_of_bases<Type_>(static_cast<ptr<typename Type_::__inherit_types>>(nullptr));

		} else {
			return true;
		}
	}

	/**/

	template <typename Ref_>
	struct ref_target;

	template <template <typename> class Ref_, typename Type_>
	struct ref_target<Ref_<Type_>> {
		using type = Type_;
	};

	template <ref_field Ref_>
	[[nodiscard]] bool is_empty_ref(ref<const Ref_> ref_) noexcept {
		if constexpr (is_actor_ref_v<Ref_>) {
			return ref_.handle() == Handle {};

		} else {
			return ref_.key() == ComponentKey {};
		}
	}

	/** Writes a resolved target into an empty ref; a field user code filled stays. */
	template <ref_field Ref_>
	[[nodiscard]] BindResult bind_ref(ref<Ref_> ref_, ref<const ResolvedTarget> target_) {
		if (not is_empty_ref(ref_)) {
			return BindResult::eSkipped;
		}

		const auto registry = engine::ActorModule::get()->getRegistry();
		const auto expected = typename ::hg::refl::query_type_id<typename ref_target<Ref_>::type>::result {}();
		if constexpr (is_actor_ref_v<Ref_>) {
			if (registry->resolve(target_.actor, expected) == nullptr) {
				return BindResult::eMistyped;
			}

			RefAccess::handle(ref_) = target_.actor;

		} else {
			if (registry->resolveComponent(target_.component, expected) == nullptr) {
				return BindResult::eMistyped;
			}

			RefAccess::key(ref_) = target_.component;
		}

		// An earlier `get()` in this epoch has cached None.
		RefAccess::epoch(ref_) = ~0uLL;
		return BindResult::eBound;
	}

	/**/

	template <typename Access_, typename Holder_>
	[[nodiscard]] BindResult bind_structured(ref<Actor> owner_, u32 holder_, u32 ordinal_, ref<const ResolvedTarget> target_) {
		ptr<Holder_> object = nullptr;
		if constexpr (std::derived_from<Holder_, Actor>) {
			object = static_cast<ptr<Holder_>>(&owner_);

		} else {
			const auto registry = engine::ActorModule::get()->getRegistry();
			const auto handle = registry->handleOf(owner_);
			object = static_cast<ptr<Holder_>>(
				registry->resolveComponent(
					ComponentKey { handle.uid(), handle.location(), ComponentSerial { holder_ } },
					Holder_::typeId
				)
			);
		}

		auto result = BindResult::eSkipped;
		if (object != nullptr) {
			u32 index = 0u;
			std::apply(
				[&](const auto&... refs_) {
					((index++ == ordinal_ ? void(result = bind_ref(object->*(refs_.member), target_)) : void()), ...);
				},
				structure_refs_of<Access_>()
			);
		}
		return result;
	}

	/**/

	template <typename Ref_>
	void push_structured_ref(
		ref<const engine::serialization::StructScopedSlot> record_,
		ref<Actor> owner_,
		u32 holder_,
		u32 ordinal_,
		bind_fn bind_,
		StringView name_
	) {
		using namespace ::hg::engine::serialization;

		if (not record_.hasRecordSlot(name_)) {
			return;
		}

		RefTarget target {};
		if constexpr (is_actor_ref_v<Ref_>) {
			target.actor = get_named_guid_slot<ActorGuid>(record_, name_);

		} else {
			const auto saved = record_.getStructSlot(name_);
			target.actor = get_named_guid_slot<ActorGuid>(saved, "actor");
			if (saved.hasRecordSlot("component")) {
				target.component = get_named_guid_slot<ComponentGuid>(saved, "component");

			} else if (saved.hasRecordSlot("entry")) {
				String key {};
				saved.getSlot<String>("entry") >> key;
				target.component = ::hg::move(key);
			}

			// Damaged data must warn as a missing component; an invalid guid could match an unnamed one.
			const auto* const guid = std::get_if<ComponentGuid>(&target.component);
			if (std::holds_alternative<std::monostate>(target.component) || (guid != nullptr && *guid == invalid_component_guid)) {
				target.component = String {};
			}
		}

		if (target.actor == invalid_actor_guid) {
			return;
		}

		const auto& root = record_.slot()->getState().root;
		const auto ctx = root != nullptr ? root->context : nullptr;
		const auto pending = ctx != nullptr ? ctx->pendingRefs() : nullptr;
		if (pending == nullptr) {
			// Nothing will bind it, so a save would drop the ref.
			owner_.markUnknownData();
			return;
		}

		pending->push(
			holder_,
			ordinal_,
			::hg::move(target),
			bind_,
			name_,
			typename ::hg::refl::query_type_id<typename ref_target<Ref_>::type>::result {}()
		);
	}

	/** Ref count of `Access_`; also rejects a `Holder_` whose list forgot its base's refs. */
	template <typename Access_, typename Holder_>
	[[nodiscard]] consteval size_t structure_ref_count() noexcept {
		static_assert(lists_base_refs<Holder_>(), "StructureRefs of a derived type must list the refs of its bases too.");
		return std::tuple_size_v<decltype(structure_refs_of<Access_>())>;
	}

	/** Pushes every saved ref of `Access_`; `base_` is the ordinal of its first ref. */
	template <typename Access_, typename Holder_>
	void push_refs(
		ref<const engine::serialization::StructScopedSlot> record_,
		ref<Actor> owner_,
		u32 holder_,
		u32 base_,
		bind_fn bind_
	) {
		std::apply(
			[&](const auto&... refs_) {
				auto ordinal = base_;
				(push_structured_ref<std::remove_cvref_t<decltype(std::declval<Holder_&>().*(refs_.member))>>(
					record_,
					owner_,
					holder_,
					ordinal++,
					bind_,
					refs_.name
				), ...);
			},
			structure_refs_of<Access_>()
		);
	}

	template <typename Access_, typename Holder_>
	void push_structured_refs(ref<const engine::serialization::StructScopedSlot> record_, ref<Actor> owner_, u32 holder_) {
		// No refs, no bind code.
		if constexpr (structure_ref_count<Access_, Holder_>() != 0uLL) {
			push_refs<Access_, Holder_>(record_, owner_, holder_, 0u, &bind_structured<Access_, Holder_>);
		}
	}

	/**/

	template <typename Holder_>
	void write_structured_refs(ref<const Holder_> self_, ref<engine::serialization::StructScopedSlot> record_) {
		using namespace ::hg::engine::serialization;

		const auto write = [&](const auto& refs_) {
			const auto& field = self_.*(refs_.member);
			const auto target = field.get();
			if (not target.has_value()) {
				return;
			}

			if constexpr (is_actor_ref_v<std::remove_cvref_t<decltype(field)>>) {
				insert_named_guid_slot<ActorGuid>(record_, refs_.name, target.value().guid());

			} else {
				const auto& component = target.value();
				const ptr<const Actor> actor = component.getOwner();
				auto saved = record_.insertStructSlot(refs_.name);
				insert_named_guid_slot<ActorGuid>(saved, "actor", actor->guid());

				const auto* const actorClass = actor->getArchetype();
				const auto serial = static_cast<u32>(component.serial());
				if (actorClass != nullptr && serial < actorClass->entries().size()) {
					saved.template insertSlot<String>("entry") << actorClass->ops().entryKey(serial);

				} else {
					insert_named_guid_slot<ComponentGuid>(saved, "component", component.guid());
				}
			}
		};

		std::apply([&write](const auto&... refs_) { (write(refs_), ...); }, holder_refs_of<Holder_>());
	}

	/** Name of the first non-empty ref whose target is gone. */
	template <typename Holder_>
	[[nodiscard]] Opt<String> find_dangling_ref(ref<const Holder_> self_) {
		Opt<String> found = None;
		const auto check = [&](const auto& refs_) {
			const auto& field = self_.*(refs_.member);
			if (not found.has_value() && not is_empty_ref(field) && not field.get().has_value()) {
				found = Some(String { refs_.name.begin(), refs_.name.end() });
			}
		};

		std::apply([&check](const auto&... refs_) { (check(refs_), ...); }, holder_refs_of<Holder_>());
		return found;
	}

	/* `nullptr` for a type without refs. */
	template <typename Type_, typename Base_>
	[[nodiscard]] constexpr auto dangling_ref_fn() noexcept -> Opt<String> (*)(ref<const Base_>) {
		if constexpr (needs_resolve_v<Type_>) {
			return [](ref<const Base_> self_) -> Opt<String> {
				return find_dangling_ref<Type_>(static_cast<cref<Type_>>(self_));
			};

		} else {
			return nullptr;
		}
	}
}
