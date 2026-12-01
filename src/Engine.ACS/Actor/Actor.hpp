#pragma once

#include <Engine.ACS/ActorModule.hpp>
#include <Engine.ACS/Serialization/SelectScheme.hpp>
#include <Engine.Common/Sal.hpp>
#include <Engine.Serialization/Access/__fwd.hpp>

#include <Engine.ACS/Handle/Epoch.hpp>
#include <Engine.ACS/Handle/Handle.hpp>

#include "ActorGuid.hpp"
#include "ActorInitializer.hpp"
#include "ActorLabel.hpp"
#include "ComponentRange.hpp"
#include "Class/ActorClass.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Async;
import Engine.Common;
import Engine.Core;
import Engine.Reflect;
#endif

namespace hg::engine::core {
	class Level;
	class Universe;
}

namespace hg::engine::serialization {
	class StructScopedSlot;
}

namespace hg {
	template <typename Type_>
	struct ActorRef;

	/**
	 * Forward Declaration
	 */
	class ActorClass;
	struct CachedActorPointer;
	class HierarchyComponent;

	// Actor record as written by `access::Structure<Actor>`; archetype actors hydrate their components from it.
	struct SerializedActor {
		ref<const engine::serialization::StructScopedSlot> record;
	};

	class IComponentRegisterContext;
	class Session;
	class Universe;

	/**
	 * The base class of every actor
	 *
	 * @author Julius
	 * @date 25.11.2021
	 */
	class Actor :
		public InheritBase<Actor> {
	public:
		ACCESS_LAYOUT
		ACCESS_STRUCTURE

		// Re-stamps the root component after an archetype slot moved.
		friend class ::hg::ActorClass;

		// Keys the actor on creation and homing.
		friend class ::hg::engine::acs::Registry;

	public:
		using this_type = Actor;

		inline constexpr static type_id typeId { "Actor"_typeId };

	public:
		/**
		 * Constructor
		 *
		 * @author Julius
		 * @date 25.11.2021
		 */
		Actor(cref<ActorInitializer> initializer_) noexcept;

		Actor(cref<this_type>) = delete;

		Actor(mref<this_type>) noexcept = delete;

		/**
		 * Destructor
		 *
		 * @author Julius
		 * @date 25.11.2021
		 */
		~Actor() noexcept override;

	public:
		/**
		 * Move Assignment
		 *
		 * @author Julius
		 * @date 25.11.2021
		 */
		ref<Actor> operator=(mref<Actor>) noexcept = delete;

		/**
		 * Copy Assignment
		 *
		 * @author Julius
		 * @date 25.11.2021
		 */
		ref<Actor> operator=(cref<Actor>) = delete;

	private:
		ActorGuid _guid;
		ActorLabel _label;
		bool _unknownData = false;

	public:
		/**
		 * Gets the unique identifier of this actor object
		 *
		 * @author Julius
		 * @date 25.11.2021
		 *
		 * @returns The actor_guid of this actor object.
		 */
		[[nodiscard]] ActorGuid guid() const noexcept;

		[[nodiscard]] ref<const ActorLabel> label() const noexcept;

		void setLabel(mref<ActorLabel> label_);

		void unsafe_set_guid(cref<ActorGuid> guid_);

		/* Set when a load met data this build does not understand; such an actor must not be saved back. */
		[[nodiscard]] bool carriesUnknownData() const noexcept;

		void markUnknownData() noexcept;

	protected:
		Opt<ref<engine::core::Universe>> _universe;
		Opt<ref<engine::core::Level>> _level;
		Opt<ref<HierarchyComponent>> _rootComponent;

	public:
		[[nodiscard]] Opt<ref<engine::core::Universe>> getUniverse() const noexcept;

		[[nodiscard]] Opt<ref<engine::core::Level>> getLevel() const noexcept;

		[[nodiscard]] Opt<ref<HierarchyComponent>> getRootComponent() const noexcept;

		void setOwnerLevel(mref<Opt<ref<engine::core::Level>>> owner_);

	private:
		// Archetype actors: their class (components sit in front of the actor in the slot); dynamic actors: nullptr.
		ptr<const ActorClass> _archetype;
		CompactSet<ptr<HierarchyComponent>> _components;

		// Next serial handed to a component of this actor; never reused.
		u32 _nextSerial = 0u;

		// Key in a handle domain; written by the registry only.
		engine::acs::Handle _handle {};

	public:
		/**
		 * @returns the archetype class of a sealed actor, or nullptr for a dynamic actor
		 */
		[[nodiscard]] ptr<const ActorClass> getArchetype() const noexcept;

	private:
		// Panics with `message_` on a sealed archetype actor; its component set is fixed (spec 11).
		void rejectSealed(std::string_view message_) const;

	private:
		template <typename Fnc_>
		void eachComponent(Fnc_&& fnc_) const {
			/**
			 *
			 */
			for (auto* const entry : getComponents()) {
				fnc_(entry);
			}
		}

		void scheduleComponentRegister(const ptr<HierarchyComponent> component_);

		void scheduleComponentRemoval(mref<ptr<HierarchyComponent>> component_);

		void scheduleComponentRelease(mref<ptr<LogicComponent>> component_) const;

	public:
		struct AddComponentOptions {
			/**
			 * TODO: We need this to be implemented, as we rely on adding components and actors during event callbacks without universe context.
			 * @deprecated
			 */
			[[deprecated]] bool autoRegister : 1 = true;
			Opt<ref<HierarchyComponent>> parent;
		};

		template <IsConstructibleComponent Component_, typename Arg0_, typename... Args_>
			requires IsConstructibleComponent<Component_, Arg0_&&, Args_&&...>
		Opt<ref<Component_>> addComponent(_In_ mref<AddComponentOptions> options_, Arg0_&& arg0_, Args_&&... args_) {

			// TODO: Rework
			auto initializer = ActorInitializer { *engine::ActorModule::get()->getRegistry() };
			auto* const created = initializer.createComponent<Component_>(
				*this,
				::hg::move(options_),
				std::forward<Arg0_>(arg0_),
				std::forward<Args_>(args_)...
			);
			if (created == nullptr) {
				return None;
			}

			return Some<ref<Component_>>(*created);
		}

		template <IsConstructibleComponent Component_>
		Opt<ref<Component_>> addComponent(_In_ mref<AddComponentOptions> options_) {

			// TODO: Rework
			auto initializer = ActorInitializer { *engine::ActorModule::get()->getRegistry() };
			auto* const created = initializer.createComponent<Component_>(*this, ::hg::move(options_));
			if (created == nullptr) {
				return None;
			}

			return Some<ref<Component_>>(*created);
		}

		template <IsConstructibleComponent Component_, typename Arg0_, typename... Args_>
			requires (not std::is_same_v<::hg::meta::peeled_t<Arg0_>, AddComponentOptions>) &&
			IsConstructibleComponent<Component_, Arg0_&&, Args_&&...>
		Opt<ref<Component_>> addComponent(Arg0_&& arg0_, Args_&&... args_) {
			if (_rootComponent.is_null()) {
				return addComponent<Component_, Arg0_, Args_...>(
					{ .parent = None },
					::hg::forward<Arg0_>(arg0_),
					hg::forward<Args_>(args_)...
				);
			}
			return addComponent<Component_, Arg0_, Args_...>(
				{ .parent = _rootComponent },
				::hg::forward<Arg0_>(arg0_),
				hg::forward<Args_>(args_)...
			);
		}

		template <IsConstructibleComponent Component_>
		Opt<ref<Component_>> addComponent() {
			if (_rootComponent.is_null()) {
				return addComponent<Component_>({ .parent = None });
			}
			return addComponent<Component_>({ .parent = _rootComponent });
		}

		[[nodiscard]] bool addComponent(_In_ mref<VolatileComponent<HierarchyComponent>> component_, _In_ Opt<ref<const AddComponentOptions>> options_);

		/**
		 * Archetype actors: computed from the class layout; dynamic actors: a view of the stored set.
		 */
		[[nodiscard]] ComponentRange getComponents() const noexcept;

		template <typename Selector_>
		[[nodiscard]] CompactArray<ptr<HierarchyComponent>> selectComponents(Selector_&& selector_) const {
			CompactArray<ptr<HierarchyComponent>> result {};
			eachComponent(
				[&](const ptr<HierarchyComponent> component_) {
					if (selector_(component_)) {
						result.emplace_back(component_);
					}
				}
			);

			return result;
		}

		template <IsConstructibleComponent Component_>
		[[nodiscard]] AutoArray<VolatileComponent<HierarchyComponent>> removeComponents(ref<Component_> component_) {

			rejectSealed("Actor::removeComponents: sealed archetype actor rejects runtime component removal");

			// An initializer list would copy the move-only element.
			auto result = AutoArray<VolatileComponent<HierarchyComponent>> {};
			result.emplace_back(VolatileComponent<Component_> { std::addressof(component_) });

			for (auto parentIndex = 0u, erasedIndex = 0u; parentIndex != result.size(); ++parentIndex) {

				const auto* const parent = result[parentIndex].get();
				for (auto* component : _components) {
					if (component->getParentComponent() == parent) {
						result.emplace_back(VolatileComponent<> { ::hg::move(component) });
					}
				}

				while (erasedIndex != result.size()) {
					_components.erase(result[erasedIndex].get());
					++erasedIndex;
				}
			}

			// The removed components die with `result`; cached component refs must not serve them.
			engine::acs::Epoch::bump();

			if (_universe.has_value()) {
				for (const auto& removal : result) {
					scheduleComponentRemoval(removal.get());
				}
			}

			return result;
		}

		template <IsConstructibleComponent Component_>
		[[nodiscard]] AutoArray<VolatileComponent<Component_>> removeComponents() {
			::hg::todo_panic();

			#if 0
			const auto removal = selectComponents(
				[](ptr<const HierarchyComponent> component_) {
					return IsType<Component_>(*component_);
				}
			);

			/**/

			auto result = AutoArray<VolatileComponent<Component_>> {};
			result.reserve(removal.size());

			for (auto* const component : removal) {
				result.emplace_back(
					removeComponent<Component_>(static_cast<ref<Component_>>(*component))
				);
			}

			/**/

			return result;
			#endif
		}

		template <IsConstructibleComponent Component_>
		void destroyComponent(ref<Component_> component_) {
			rejectSealed("Actor::destroyComponent: sealed archetype actor rejects runtime component removal");

			auto* const address = std::addressof(component_);
			_components.erase(address);

			/**/

			for (auto measured = _components.size() - 1; measured != _components.size(); measured = _components.size()) {
				const auto nextIt = std::ranges::find(
					_components.values(),
					address,
					[](const auto* const component_) { return component_->getParentComponent(); }
				);

				if (nextIt != _components.end()) {
					destroyComponent(**nextIt);
				}
			}

			/**/

			if (_universe.has_value()) {
				scheduleComponentRemoval(clone(address));
			}

			// The component is released below; cached component refs must not serve it.
			engine::acs::Epoch::bump();

			scheduleComponentRelease(address);
		}

	public:
		/**
		 * Callback to register all related components of this actor
		 *
		 * @author Julius
		 * @date 01.12.2021
		 *
		 * @param universe_ The universe where is actor will be committed to.
		 * @param context_ The context where to register components.
		 */
		void registerComponents(_In_ ref<engine::core::Universe> universe_, _Inout_ ref<IComponentRegisterContext> context_);

		void unregisterComponents(_Inout_ ref<IComponentRegisterContext> context_);

	public:
		// Test-only: positions the serial counter to reach exhaustion.
		void debugSetNextSerial(const u32 next_) noexcept;
	};

	/**/

	template <class ActorType_ = Actor>
	class VolatileActor final :
		public UniquePtr<ActorType_, void(*)(ptr<Actor>)> {
	public:
		template <class Type_>
		friend class VolatileActor;

	public:
		using this_type = VolatileActor<ActorType_>;
		using actor_type = ActorType_;
		using base_type = UniquePtr<ActorType_, void(*)(ptr<Actor>)>;

	public:
		using base_type::base_type;

		VolatileActor() = delete;

		constexpr explicit VolatileActor(_Inout_ mref<ptr<ActorType_>> actor_) noexcept :
			base_type(actor_, VolatileActor<Actor>::destroy) {}

		template <class Type_>
		constexpr explicit VolatileActor(_Inout_ mref<VolatileActor<Type_>> other_) noexcept :
			// TODO: Replace with secure down cast
			base_type(static_cast<typename base_type::pointer>(other_.release()), VolatileActor<Actor>::destroy) {}

	public:
		static void destroy(ptr<Actor> obj_);
	};

	/**/

	/**
	 * Registers a new ActorClass to the engine
	 *
	 * @author Julius
	 * @date 25.11.2021
	 *
	 * @param class_ The reflected actor class instance to register.
	 *
	 * @returns True if register succeeded, otherwise false
	 */
	extern bool RegisterActorClass(_In_ ptr<const ActorClass> class_) noexcept;

	/**
	 * Registers a new ActorType to the engine
	 *
	 * @author Julius
	 * @date 25.11.2021
	 *
	 * @details This template invocation will automatically generate a reflected ActorClass to register to the engine
	 *
	 * @tparam ActorType_ The actor class type to register
	 *
	 * @returns True if register succeeded, otherwise false
	 */
	template <class ActorType_>
	bool RegisterActorClass() noexcept {
		return RegisterActorClass(&ActorType_::actorClass());
	}

	/**
	 * Runtime lookup of a registered archetype class (deserialization, editor, data-driven spawn)
	 *
	 * @details Template paths (`CreateActor<T>()`) reach `T::actorClass()` directly and need no registration.
	 *
	 * @param typeId_ The type id of the actor type.
	 *
	 * @returns The class registered for the type id, otherwise None
	 */
	[[nodiscard]] extern Opt<ref<const ActorClass>> FindActorClass(_In_ type_id typeId_) noexcept;

	/**
	 * Create a new default actor object
	 *
	 * @details This will not populate the scene like calling a actor spawn function.
	 *
	 * @author Julius
	 * @date 25.11.2021
	 *
	 * @returns A pointer to the newly created actor if succeeded, otherwise nullptr
	 */
	[[nodiscard]] extern VolatileActor<> CreateActor();

	/**
	 * Create a new default actor object
	 *
	 * @details This will not populate the scene like calling a actor spawn function.
	 *
	 * @author Julius
	 * @date 25.11.2021
	 *
	 * @returns A future, containing the newly created actor if succeeded, otherwise nullptr
	 */
	[[nodiscard]] extern Future<VolatileActor<>> CreateActor(async_t);

	/**
	 * Creates a new actor object based on given actor class
	 *
	 * @details This will not populate the scene like calling a actor spawn function.
	 *
	 * @author Julius
	 * @date 25.11.2021
	 *
	 * @param class_ The meta class of the (dynamic, pooled) actor type to instantiate
	 *
	 * @returns A pointer to the newly created actor if succeeded, otherwise nullptr
	 */
	[[nodiscard]] extern VolatileActor<> CreateActor(_In_ ptr<const MetaClass> class_) noexcept;

	/**
	 * Creates a new archetype actor in the volatile domain
	 *
	 * @details This will not populate the scene; `addActor` relocates it into the level's region.
	 *
	 * @param class_ The archetype class to instantiate.
	 *
	 * @returns A pointer to the newly created actor
	 */
	[[nodiscard]] extern VolatileActor<> CreateActor(_In_ ptr<const ActorClass> class_) noexcept;

	template <class ActorType_>
	[[nodiscard]] VolatileActor<ActorType_> CreateActor() {
		if constexpr (requires { { ActorType_::actorClass() } -> std::same_as<const TypedActorClass<ActorType_>&>; }) {
			return VolatileActor<ActorType_> { CreateActor(static_cast<ptr<const ActorClass>>(&ActorType_::actorClass())) };
		} else {
			// Typed path: the meta-class overload needs a pool registered beforehand; this one creates it on first use.
			auto& registry = *engine::ActorModule::get()->getRegistry();
			return VolatileActor<ActorType_> {
				registry.createActor<ActorType_>(engine::acs::volatileDomain, ActorInitializer { registry })
			};
		}
	}

	/**
	 * Create a new actor object based on given actor class
	 *
	 * @details This will not populate the scene like calling a actor spawn function.
	 *
	 * @author Julius
	 * @date 26.11.2021
	 *
	 * @param class_ The actor class to instantiate.
	 * @param serialized_ The serialized data to use.
	 *
	 * @returns A future, containing the newly created actor is succeeded, otherwise nullptr
	 */
	[[nodiscard]] extern Future<VolatileActor<>> CreateActor(
		_In_ ptr<const ActorClass> class_,
		_In_ cref<SerializedActor> serialized_
	) noexcept;

	/**
	 * Creates a new actor object equivalent to given actor object
	 *
	 * @details This will not populate the scene like calling a actor spawn function.
	 *
	 * @author Julius
	 * @date 25.11.2021
	 *
	 * @param actor_ The actor to clone from.
	 * @param universe_ The universe where to create the new actor
	 *
	 * @returns A future, containing the newly created actor if succeeded, otherwise nullptr
	 */
	[[nodiscard]] extern Future<Opt<ActorRef<Actor>>> CloneActorInto(
		_In_ cref<Actor> actor_,
		_In_ cref<Universe> universe_
	) noexcept;

	/**
	 * Creates a new actor object based on given actor class and mounts it
	 *
	 * @author Julius
	 * @date 25.11.2021
	 *
	 * @param class_ The actor class to instantiate.
	 * @param universe_ The universe where to create and place the new actor
	 *
	 * @returns A future, containing the ref to the newly created and mounted actor if succeeded, otherwise None
	 */
	[[nodiscard]] extern Future<Opt<ActorRef<Actor>>> SpawnActor(
		_In_ ptr<const ActorClass> class_,
		_In_ cref<Universe> universe_
	) noexcept;

	/**
	 * Creates a new actor object based on given actor class and mounts it
	 *
	 * @author Julius
	 * @date 25.11.2021
	 *
	 * @details Will populate the instantiated actor by given serialized data
	 *
	 * @param class_ The actor class to instantiate.
	 * @param serialized_ The serialized data to use.
	 * @param universe_ The universe where to create and place the new actor
	 *
	 * @returns A future, containing the ref to the newly created and mounted actor if succeeded, otherwise None
	 */
	[[nodiscard]] extern Future<Opt<ActorRef<Actor>>> SpawnActor(
		_In_ ptr<const ActorClass> class_,
		_In_ cref<SerializedActor> serialized_,
		_In_ cref<Universe> universe_
	) noexcept;

	/**
	 * Creates `count_` actors of an archetype class directly in a level's region and mounts them
	 *
	 * @details Allocation and construction are batched; components register one by one with the scene
	 *  of a level that is committed to a universe. Actor and component constructors and `init_` must not throw.
	 *
	 * @param class_ The archetype class to instantiate.
	 * @param count_ The number of actors to create.
	 * @param init_ Called once per actor with its batch index, before the actor is mounted.
	 * @param universe_ The universe whose root level is used when no level is given.
	 * @param level_ The level where to place the actors.
	 *
	 * @returns A future, containing refs to the mounted actors in batch order
	 */
	[[nodiscard]] extern Future<Vector<ActorRef<Actor>>> SpawnActors(
		_In_ ptr<const ActorClass> class_,
		_In_ size_t count_,
		_In_ FnRef<void(ref<Actor>, size_t)> init_,
		_In_ ref<const Universe> universe_,
		_In_ Opt<ref<engine::core::Level>> level_ = None
	);

	/**
	 * Destroys the provided volatile actor instance
	 *
	 * @param actor_ The volatile actor to destroy.
	 *
	 * @returns True if succeeded, otherwise false.
	 */
	[[nodiscard]] extern bool Destroy(mref<VolatileActor<>> actor_) noexcept;
}
