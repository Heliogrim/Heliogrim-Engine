#pragma once

#include "ActorPoolWrapper.hpp"
#include "Housekeeping.hpp"
#include "Pool.hpp"
#include "PoolWrapper.hpp"
#include "Traits.hpp"
#include "Actor/ActorGuid.hpp"
#include "Archetype/LayoutInfo.hpp"
#include "Change/ChangeClock.hpp"
#include "Change/ChangeCursor.hpp"
#include "Change/ChangeKinds.hpp"
#include "Change/ChangeReaders.hpp"
#include "Change/ChangeWish.hpp"
#include "Change/NumberStore.hpp"
#include "Change/TeleportList.hpp"
#include "Cluster/ClusterRegion.hpp"
#include "Cluster/RelocationBarrier.hpp"
#include "Cluster/Span.hpp"
#include "Component/ComponentGuid.hpp"
#include "Component/ComponentTypeId.hpp"
#include "Handle/HandleTable.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.Common;
import Engine.Reflect;
#endif

namespace hg {
	/**
	 * Forward Declaration
	 */
	class Actor;
	class ActorClass;
	class ActorInitializer;
}

namespace hg::engine::acs {
	namespace detail {
		// Whether a type declares its own meta class, rather than inheriting its base's.
		template <typename Type_>
		concept OwnMeta = requires {
			typename Type_::template meta_class<Type_>;
		} && std::is_same_v<typename Type_::template meta_class<>, typename Type_::template meta_class<Type_>>;
	}

	class Registry {
	public:
		friend class ::hg::engine::acs::Housekeeping;

	public:
		using size_type = size_t;

		template <typename PooledType_>
		using ComponentPool = Pool<ComponentGuid, PooledType_, invalid_component_guid>;

		using ComponentPoolWrapperBase = PoolWrapperBase<ComponentGuid>;

		template <typename PooledType_>
		using ComponentPoolWrapper = PoolWrapper<PooledType_, ComponentGuid, invalid_component_guid>;

		template <typename PooledType_>
		using ActorPool = Pool<ActorGuid, PooledType_, invalid_actor_guid>;

	public:
		explicit Registry();

		/**
		 * Destructor
		 *
		 * @author Julius
		 * @date 29.10.2021
		 */
		~Registry();

		#pragma region Component Pooling

	private:
		DenseMap<type_id, ptr<ComponentPoolWrapperBase>> _pools;

	protected:
		void removeActorComponent(ref<const ComponentGuid> guid_, ref<const ComponentTypeId> typeId_);

	public:
		/**
		 * Pool Operations
		 */

		/**
		 * Gets or create pool
		 *
		 * @tparam ComponentType_ Type of the value to get a pool of.
		 *
		 * @returns The existing or create pool.
		 */
		template <typename ComponentType_>
		[[nodiscard]] ComponentPool<ComponentType_>& getOrCreateComponentPool() {

			using pool_type = ComponentPool<ComponentType_>;
			using wrapper_type = ComponentPoolWrapper<ComponentType_>;

			auto ptr = &pool_type::getOrCreate();

			// Temporary
			constexpr auto typeId = refl::TypeId<ComponentType_>();
			auto mapped = _pools[typeId];

			if (mapped == nullptr) {
				_pools[typeId] = new wrapper_type(ptr);
			}

			return *ptr;
		}

		/**
		 * Gets the pool
		 *
		 * @tparam ComponentType_ Type of the value to get a pool of.
		 *
		 * @returns A reference to a pool of value type.
		 */
		template <typename ComponentType_>
		[[nodiscard]] ComponentPool<ComponentType_>& pool() {

			using pool_type = ComponentPool<ComponentType_>;
			auto* ptr = pool_type::get();

			return *ptr;
		}

	public:
		/**
		 * Unsafe get of a value reference
		 *
		 * @tparam ComponentType_ Type of the value.
		 * @param  key_ The key.
		 *
		 * @returns A reference to a value.
		 */
		template <typename ComponentType_>
		ComponentType_& unsafe_get(const ComponentGuid& key_) {
			return pool<ComponentType_>().unsafe_get(key_);
		}

		/**
		 * Gets a value pointer using the given key
		 *
		 * @tparam ComponentType_ Type of the value to get.
		 * @param  key_ The key.
		 *
		 * @returns Null if it fails, else a pointer to a value.
		 */
		template <typename ComponentType_>
		ComponentType_* get(const ComponentGuid& key_) {
			return pool<ComponentType_>().get(key_);
		}

	public:
		template <class ValueType_, typename... Args_>
		[[nodiscard]] VolatileComponent<ValueType_> acquireActorComponent(ref<const ComponentGuid> guid_, Args_&&... args_) {

			auto& pool = getOrCreateComponentPool<ValueType_>();
			auto result = pool.emplace(guid_, ComponentGuid { guid_ }, std::forward<Args_>(args_)...);

			return VolatileComponent<ValueType_> { result.second ? result.first : nullptr };
		}

		void releaseActorComponent(mref<VolatileComponent<>> component_);

		template <ClassHasMeta ValueType_>
		void releaseActorComponent(mref<VolatileComponent<ValueType_>> component_) {
			releaseActorComponent(static_cast<mref<VolatileComponent<>>>(component_));
		}

		#pragma endregion
		#pragma region Actor Pooling

	private:
		DenseMap<type_id, ptr<ActorPoolWrapperBase>> _actorPools;

	public:
		template <typename ActorType_>
		const ptr<ActorPool<ActorType_>> getOrCreateActorPool() {

			using pool_type = ActorPool<ActorType_>;
			using wrapper_type = ActorPoolWrapper<ActorType_>;

			// TODO: Change static lifetime to scoped one
			auto* const pool = &pool_type::getOrCreate();

			constexpr auto typeId = refl::TypeId<ActorType_>();
			const auto* const mapped { _actorPools[typeId] };

			if (mapped == nullptr) {
				_actorPools[typeId] = new wrapper_type(pool);
			}

			return pool;
		}

	public:
		/* Pooled creation takes a handle domain; the actor gets a key there. All of them return nullptr if the domain is full, or if `guid_` is already live in this actor type's pool (debug asserts). */
		template <ClassHasMeta ActorType_> requires std::derived_from<ActorType_, Actor>
		[[nodiscard]] ptr<ActorType_> createActor(
			const DomainId domain_,
			ref<const ActorGuid> guid_,
			ref<const ActorInitializer> initializer_
		) noexcept {

			hackActorInit(initializer_, guid_);

			auto* const pool { getOrCreateActorPool<ActorType_>() };
			const auto [actor, inserted] = pool->emplace(guid_, initializer_);
			if (not inserted) {
				::hg::assertd(false && "duplicate actor guid");
				return nullptr;
			}

			actor->unsafe_set_guid(guid_);
			if (not bindKey(actor, domain_)) {
				pool->erase(guid_);
				return nullptr;
			}

			return actor;
		}

		template <ClassHasMeta ActorType_> requires std::derived_from<ActorType_, Actor>
		[[nodiscard]] ptr<ActorType_> createActor(const DomainId domain_, ref<const ActorInitializer> initializer_) noexcept {
			return createActor<ActorType_>(domain_, generate_actor_guid(), initializer_);
		}

		[[nodiscard]] ptr<Actor> createActor(
			const DomainId domain_,
			const ptr<const MetaClass> actorClass_,
			ref<const ActorInitializer> initializer_
		);

		[[nodiscard]] ptr<Actor> createActor(
			const DomainId domain_,
			const ptr<const MetaClass> actorClass_,
			ref<const ActorInitializer> initializer_,
			std::nothrow_t
		) noexcept;

	public:
		[[nodiscard]] ptr<Actor> createActor(const DomainId domain_, ref<const ActorInitializer> initializer_) noexcept;

		void destroyActor(mref<ptr<Actor>> actor_);

		/* O(1) lookup in the guid table; actors in volatileDomain have no stable identity and are not found [54]. */
		[[nodiscard]] bool contains(ref<const ActorGuid> guid_) const noexcept;

		/* Pooled components only; archetype components live inside their actor's slot and have no guid lookup. */
		[[nodiscard]] bool contains(ref<const ComponentGuid> guid_) const noexcept;

		/* @returns the key of the live actor with that guid outside volatileDomain, else None */
		[[nodiscard]] Opt<Handle> findHandle(ref<const ActorGuid> guid_) const noexcept;

	private:
		void hackActorInit(cref<ActorInitializer> initializer_, cref<ActorGuid> guid_) const noexcept;

		/* Takes a fresh key for a pooled actor in `domain_` and stores it in the actor; false if the domain is full. */
		[[nodiscard]] bool bindKey(ptr<Actor> actor_, DomainId domain_) noexcept;

		/* Guid table [46, 54]: `indexGuid` skips volatileDomain, keeps the first entry on a duplicate; `rehomeGuid` updates the key of a moved actor; `unindexGuid` erases only the actor's own entry. */
		void indexGuid(ref<const Actor> actor_);

		void rehomeGuid(ref<const Actor> actor_);

		void unindexGuid(ref<const Actor> actor_);

		/* Misses of `resolve` end here: looks the uid up in the move map [51]. */
		[[nodiscard]] ptr<Actor> relocated(Handle handle_) const noexcept;

		#pragma endregion
		#pragma region Archetype Clusters

	private:
		struct Domain {
			explicit Domain(const DomainId id_, ref<const ChangeClock> clock_, ref<ChangeReaders> readers_) :
				handles(id_),
				numbers(clock_, id_, readers_) {}

			HandleTable handles;
			NumberStore numbers;
			// Declared after `handles`: regions release their handles on destruction.
			DenseMap<ptr<const ActorClass>, uptr<ClusterRegion>> regions;
			// Set while releaseDomain force-destroys live entries; the domain must not be freed under it.
			bool releasing = false;
		};

		struct SlotLocation {
			ptr<Domain> domain;
			ptr<ClusterRegion> region;
			ptr<std::byte> slot;
			Handle handle;
		};

		DenseMap<type_id, ptr<const ActorClass>> _classes;
		ChangeClock _changes;
		// Domains with regions, including volatileDomain once used.
		DenseMap<DomainId, uptr<Domain>> _domains;
		// Domain that is kept empty for the next acquireDomain; volatileDomain if none.
		DomainId _spare = volatileDomain;

	private:
		[[nodiscard]] SlotLocation locate(cref<Actor> actor_) const;

		[[nodiscard]] ref<Domain> domainFor(DomainId domain_);

		[[nodiscard]] ref<ClusterRegion> regionFor(DomainId domain_, ptr<const ActorClass> class_);

		/* Frees an empty domain, or keeps it as the single spare. Call it as the last step: it invalidates references into the domain. */
		void freeIfEmpty(DomainId domain_);

		void forEachSpan(
			ComponentTag tag_,
			ptr<const MetaClass> meta_,
			FnRef<void(std::byte* base_, u32 count_, u32 stride_)> fn_
		) const;

		// Housekeeping: retired slots become claimable again.
		bool reclaimSlots();

		// Gives every component a place in the store of the actor's domain. Numbers from an older place move along.
		void attachNumbers(ref<Actor> actor_);

		// Gives the places back; call it while the components are still there.
		void detachNumbers(ref<Actor> actor_) noexcept;

	public:
		/**
		 * Adds an archetype class to the runtime lookup; idempotent.
		 *
		 * @returns false if `class_` is null or another class holds its type id
		 */
		bool registerActorClass(ptr<const ActorClass> class_) noexcept;

		[[nodiscard]] Opt<ref<const ActorClass>> findActorClass(type_id typeId_) const noexcept;

	public:
		/**
		 * Acquires a domain for cluster regions; hands out the spare first.
		 */
		[[nodiscard]] DomainId acquireDomain();

		/**
		 * Returns every chunk and the handle table of a domain now. Strict: live actors are a bug, they are reported,
		 * asserted on in debug builds and destroyed.
		 */
		void releaseDomain(const DomainId domain_);

		[[nodiscard]] bool hasDomain(DomainId domain_) const noexcept;

	public:
		/**
		 * @returns the region of `class_` in `domain_`, or nullptr if none exists
		 */
		[[nodiscard]] ptr<const ClusterRegion> region(DomainId domain_, ptr<const ActorClass> class_) const noexcept;

	public:
		/**
		 * Allocates and constructs `count_` archetype actors in `domain_`, one construct call per contiguous run.
		 */
		[[nodiscard]] Vector<ptr<Actor>> createActors(ptr<const ActorClass> class_, size_t count_, DomainId domain_);

		/**
		 * Homes an actor in `domain_`; an archetype actor is relocated into a region, a pooled one only takes a new key.
		 * The uid stays, the location changes.
		 *
		 * @returns the actor's new address, or `actor_` if it is in that domain already or the domain is full
		 */
		[[nodiscard]] ptr<Actor> moveActor(ptr<Actor> actor_, const DomainId domain_);

		/**
		 * Runs the destructors and releases the handle now; the slot is reused only after housekeeping.
		 */
		void destroyArchetypeActor(ptr<Actor> actor_);

		/**
		 * @returns the key of an actor, or an invalid handle
		 */
		[[nodiscard]] Handle handleOf(cref<Actor> actor_) const;

		[[nodiscard]] ptr<Actor> resolve(Handle handle_) const noexcept;

		/**
		 * @returns the resolved actor, or nullptr if its class is not expected_ or derived from it; handles may come from files
		 */
		[[nodiscard]] ptr<Actor> resolve(Handle handle_, type_id expected_) const noexcept;

		/**
		 * @returns the component of key_.serial in the resolved actor, or nullptr if the actor is gone, the serial is
		 *	unknown or removed, or the component is not of (or derived from) expected_
		 */
		[[nodiscard]] ptr<LogicComponent> resolveComponent(ref<const ComponentKey> key_, type_id expected_) const noexcept;

		/**
		 * Visits the archetype regions of all levels (volatile domain excluded): one span per contiguous
		 * run of live slots per layout entry whose type is `Type_` or derives from it.
		 * shortcut: derivation is read from meta classes, so a `Type_` without its own meta class matches exactly;
		 * give such a type `InheritMeta` once derived queries on it are needed.
		 */
		template <typename Type_>
		void forEachSpan(FnRef<void(ComponentSpan<Type_>)> fn_) const {
			ptr<const MetaClass> meta = nullptr;
			if constexpr (detail::OwnMeta<Type_>) {
				meta = Type_::getStaticMetaClass();
			}
			forEachSpan(
				ComponentTag::of<Type_>(),
				meta,
				[&fn_](std::byte* const base_, const u32 count_, const u32 stride_) {
					fn_(ComponentSpan<Type_> { base_, count_, stride_ });
				}
			);
		}

		#pragma endregion

	private:
		// uid -> current location, only for actors that changed domain [51]; erased on destroy.
		MoveMap _moved;
		// guid -> key for actors outside volatileDomain [46, 54]; written when an actor enters a level domain.
		DenseMap<ActorGuid, Handle> _guids;
		TeleportList _teleports;

	public:
		[[nodiscard]] ref<const ChangeClock> changes() const noexcept;

		/** Closes the current number: later writes get a higher one. Sync points only. @returns the closed number
		 *  A writer outside the stages that overlaps this may keep the closed number and be missed. */
		ChangeNumber closeChanges() noexcept;

		[[nodiscard]] ref<TeleportList> teleports() noexcept;

		[[nodiscard]] ref<const MoveMap> moved() const noexcept;

		[[nodiscard]] u32 debugMovedCount() const noexcept;

	private:
		// Domain stores keep a reference; none of them reads it while being destroyed.
		ChangeReaders _readers;

	public:
		/**
		 * Equal wishes share one id. Sync points only: beside it, actors and components may only be created, and only
		 * in a domain that exists already; none may be moved or destroyed. Adds and removals must not overlap.
		 */
		[[nodiscard]] ChangeReaderId addChangeReader(const std::span<const ChangeWish> wishes_);

		/**
		 * Once per `addChangeReader`. Sync points only, under the same rules.
		 */
		void removeChangeReader(const ChangeReaderId reader_) noexcept;

		/**
		 * Reports what changed since the last call with this cursor, parents before children, each once.
		 * Only what its reader wants; all of that the first time.
		 * Reads numbers only: a callback must know the component as its own before it reads a value, as other scenes'
		 * actors are visited too. The callback must not create, move or destroy actors or components.
		 * What a callback writes is reported by the next read, and may already be by this one.
		 * A parent in another actor does not count: its change does not visit the child, and the child may come first.
		 * A change on a component of the child's own actor does visit that actor, and then the foreign parent counts.
		 * Sync points only: no writer runs.
		 */
		void forEachChanged(ref<ChangeCursor> cursor_, const FnRef<void(ref<HierarchyComponent>, ChangeKinds)> fn_) const;

	private:
		Housekeeping _housekeeping;

	public:
		[[nodiscard]] ref<Housekeeping> housekeeping() noexcept;

	private:
		RelocationBarrier _relocation;

	public:
		[[nodiscard]] ref<RelocationBarrier> relocation() noexcept;

		/**
		 * Builds a request that empties `chunk_` of the class's region in `domain_`; for tests and compaction drivers.
		 *
		 * @returns None if the class has no region in `domain_`; never creates one
		 */
		[[nodiscard]] Opt<MoveRequest> debugMoveRequest(const DomainId domain_, ptr<const ActorClass> class_, u32 chunk_);

		[[nodiscard]] u32 debugLiveEntries(const DomainId domain_) const noexcept;

		/** Destroys every live actor of `domain_`; a missing domain is a no-op. For test teardown and releaseDomain. */
		void debugDestroyLive(const DomainId domain_);

		/**
		 * Housekeeping point: commit, apply the barrier, hand each table to `relocate_` in order, then bump the
		 * epoch if any slot was reclaimed or moved.
		 */
		void housekeep(FnRef<void(ref<const RelocationTable>)> relocate_);

	public:
		/** Test-only. */
		void debugStartChangesAt(const ChangeNumber number_) noexcept;
	};
}
