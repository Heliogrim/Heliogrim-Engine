#pragma once

#include <Engine.Common/Sal.hpp>

#include "../Universe/Universe.hpp"

#if not defined(HG_MODULE_INTERFACE_UNIT)
import Engine.ACS;
import Engine.Async;
import Engine.Common;
#endif

namespace hg::engine::core {
	class Level;
}

namespace hg {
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
		_In_ ref<const Actor> actor_,
		_In_ ref<const Universe> universe_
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
		_In_ ref<const Universe> universe_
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
		_In_ ref<const SerializedActor> serialized_,
		_In_ ref<const Universe> universe_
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
}
