#include "SpawnLightActor.hpp"

import Editor.Action;
import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Graphics.Components;
import Engine.Level;
import Heliogrim;
import Heliogrim.Actors;
import std;

using namespace hg::editor::scene::actions;
using namespace hg;

/**/

[[nodiscard]] static Result<void, std::runtime_error> spawnLightActorImpl(
	ref<const math::Location> location_,
	ref<const SpawnLightActorOptions> options_,
	ref<Opt<ActorRef<>>> actorRef_
);

[[nodiscard]] static Result<void, std::runtime_error> despawnLightActorImpl(ref<Opt<ActorRef<>>> actorRef_);

/**/

SpawnLightActor::SpawnLightActor(mref<math::Location> location_, mref<SpawnLightActorOptions> options_) :
	DelegateAction(
		fallible_type { [this, location_, options_] { return spawnLightActorImpl(location_, options_, _actorRef); } },
		fallible_type { [this] { return despawnLightActorImpl(_actorRef); } }
	) {}

SpawnLightActor::~SpawnLightActor() = default;

void SpawnLightActor::claims(ref<Vector<ActionClaim>> out_) const {
	// Spawn targets the universe's root level (see Universe::addActor).
	const auto universe = GetUniverse();
	if (not universe.valid()) {
		return;
	}

	const auto level = universe.unwrap()->getRootLevel();
	if (level != nullptr) {
		out_.emplace_back(ActionClaim { reinterpret_cast<std::uintptr_t>(level.get()), ResourceAccessMode::eReadWrite });
	}
}

/**/

Result<void, std::runtime_error> spawnLightActorImpl(
	ref<const math::Location> location_,
	ref<const SpawnLightActorOptions> options_,
	ref<Opt<ActorRef<>>> actorRef_
) {
	::hg::assertrt(options_.is<SpawnDirectionalLightActorOptions>());
	const auto& options = options_.as<SpawnDirectionalLightActorOptions>();

	return editor::applyEdit(
		[&] {
			auto universe = GetUniverse();
			if (not universe.valid()) {
				throw std::runtime_error { "There is no universe to spawn the actor in." };
			}

			auto volatileActor = CreateActor();
			auto component = volatileActor->addComponent<DirectionalLightComponent>();

			component->setLuminance(options.luminance);
			component->setDirection(options.direction);

			auto root = volatileActor->getRootComponent();
			auto next = root->getLocalTransform();
			next.setLocation(math::Location { location_ });
			root->setLocalTransform(next);

			actorRef_ = universe.addActor(VolatileActor<> { ::hg::move(volatileActor) });
			if (actorRef_ == None) {
				throw std::runtime_error { "The root level cannot take the actor." };
			}
		}
	);
}

Result<void, std::runtime_error> despawnLightActorImpl(ref<Opt<ActorRef<>>> actorRef_) {
	if (actorRef_ == None) {
		return Expected<void> {};
	}

	auto result = editor::applyEdit(
		[&actorRef_] {
			auto actor = actorRef_->get();
			if (actor != None) {
				GetUniverse().destroyActor(std::addressof(actor.value()));
			}
		}
	);
	if (result.has_value()) {
		actorRef_ = None;
	}

	return result;
}
