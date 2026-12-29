#include "SpawnShapeActor.hpp"

import Editor.Action;
import Editor.Assets.Default;
import Engine.ACS;
import Engine.Assets.Database;
import Engine.Common;
import Engine.Core;
import Engine.Level;
import Heliogrim;
import Heliogrim.Actors;
import std;

using namespace hg::editor::scene::actions;
using namespace hg;

/**/

[[nodiscard]] static Result<void, std::runtime_error> spawnActorImpl(
	SpawnShapeActor::ShapeType shapeType_,
	ref<const math::Location> location_,
	ref<Opt<ActorRef<>>> actorRef_
);

[[nodiscard]] static Result<void, std::runtime_error> despawnActorImpl(ref<Opt<ActorRef<>>> actorRef_);

/**/

SpawnShapeActor::SpawnShapeActor(ShapeType shapeType_, mref<math::Location> location_) :
	DelegateAction(
		fallible_type { [this, shapeType_, location_] { return spawnActorImpl(shapeType_, location_, _actorRef); } },
		fallible_type { [this] { return despawnActorImpl(_actorRef); } }
	) {}

SpawnShapeActor::~SpawnShapeActor() = default;

void SpawnShapeActor::claims(ref<Vector<ActionClaim>> out_) const {
	// Spawn targets the universe's root level (see Universe::addActor).
	const auto universe = GetUniverse();
	if (not universe.valid()) {
		return;
	}

	const auto level = universe.unwrap()->getRootLevel();
	if (level != nullptr) {
		out_.push_back(ActionClaim { reinterpret_cast<std::uintptr_t>(level.get()), ResourceAccessMode::eReadWrite });
	}
}

/**/

Result<void, std::runtime_error> spawnActorImpl(
	SpawnShapeActor::ShapeType shapeType_,
	ref<const math::Location> location_,
	ref<Opt<ActorRef<>>> actorRef_
) {
	const auto materialQuery = Heliogrim::assets().find<GraphicsMaterialAssetHandle>(editor::assets::materials::default_brdf_guid);
	::hg::assertrt(materialQuery.flags & AssetDatabaseResultType::eSuccess);

	return editor::applyEdit(
		[&] {
			auto universe = GetUniverse();
			if (not universe.valid()) {
				throw std::runtime_error { "There is no universe to spawn the actor in." };
			}

			auto volatileActor = [&]() -> VolatileActor<> {
				if (shapeType_ == SpawnShapeActor::ShapeType::eBox) {
					auto boxActor = CreateActor<BoxShapeGeometryActor>();
					boxActor->get<"geometry">().setInstanceMaterial(materialQuery.value);
					return VolatileActor<> { ::hg::move(boxActor) };

				} else if (shapeType_ == SpawnShapeActor::ShapeType::eSphere) {
					auto sphereActor = CreateActor<SphereShapeGeometryActor>();
					sphereActor->get<"geometry">().setInstanceMaterial(materialQuery.value);
					return VolatileActor<> { ::hg::move(sphereActor) };

				} else {
					std::unreachable();
				}
			}();

			auto root = volatileActor->getRootComponent();
			auto next = root->getLocalTransform();
			next.setLocation(math::Location { location_ });
			root->setLocalTransform(next);

			actorRef_ = universe.addActor(::hg::move(volatileActor));
			if (actorRef_ == None) {
				throw std::runtime_error { "The root level cannot take the actor." };
			}
		}
	);
}

Result<void, std::runtime_error> despawnActorImpl(ref<Opt<ActorRef<>>> actorRef_) {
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
