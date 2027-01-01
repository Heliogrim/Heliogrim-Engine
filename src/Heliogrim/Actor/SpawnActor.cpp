#include "SpawnActor.hpp"

import Engine.ACS;
import Engine.Asserts;
import Engine.Async;
import Engine.Common;
import Engine.Core;
import Engine.Level;
import Engine.Logging;

using namespace hg;

/**/

namespace {
	[[nodiscard]] ref<engine::acs::Registry> actorRegistry() noexcept;

	[[nodiscard]] Opt<Vector<ActorRef<>>> spawnInto(
		const ptr<const ActorClass> class_,
		const size_t count_,
		const FnRef<void(ref<Actor>, size_t)> init_,
		ref<const Universe> universe_,
		Opt<ref<engine::core::Level>> level_
	);
}

Future<Opt<ActorRef<>>> hg::CloneActorInto(ref<const Actor> actor_, ref<const Universe> universe_) noexcept {
	::hg::todo_panic();
}

Future<Opt<ActorRef<>>> hg::SpawnActor(ptr<const ActorClass> class_, ref<const Universe> universe_) noexcept {
	auto refs = spawnInto(class_, 1uLL, [](ref<Actor>, size_t) {}, universe_, None);
	if (refs == None || refs.value().empty()) {
		return Future<Opt<ActorRef<>>>::ready(None);
	}

	return Future<Opt<ActorRef<>>>::ready(Some(refs.value().front()));
}

Future<Opt<ActorRef<>>> hg::SpawnActor(
	ptr<const ActorClass> class_,
	ref<const SerializedActor> serialized_,
	ref<const Universe> universe_
) noexcept {
	auto created = ::hg::await(CreateActor(class_, serialized_)).value();
	if (created == nullptr) {
		return Future<Opt<ActorRef<>>>::ready(None);
	}

	const auto level = universe_.unwrap()->getRootLevel();
	if (level == nullptr) {
		return Future<Opt<ActorRef<>>>::ready(None);
	}

	return Future<Opt<ActorRef<>>>::ready(ActorRef<>::of(level->addActor(::hg::move(created))));
}

Future<Vector<ActorRef<>>> hg::SpawnActors(
	ptr<const ActorClass> class_,
	size_t count_,
	FnRef<void(ref<Actor>, size_t)> init_,
	ref<const Universe> universe_,
	Opt<ref<engine::core::Level>> level_
) {
	auto refs = spawnInto(class_, count_, init_, universe_, level_);
	if (refs == None) {
		return Future<Vector<ActorRef<>>>::ready(Vector<ActorRef<>> {});
	}

	return Future<Vector<ActorRef<>>>::ready(::hg::move(refs).value());
}

/**/

namespace {
	[[nodiscard]] ref<engine::acs::Registry> actorRegistry() noexcept {
		return *engine::ActorModule::get()->getRegistry();
	}

	[[nodiscard]] Opt<Vector<ActorRef<>>> spawnInto(
		const ptr<const ActorClass> class_,
		const size_t count_,
		const FnRef<void(ref<Actor>, size_t)> init_,
		ref<const Universe> universe_,
		Opt<ref<engine::core::Level>> level_
	) {
		const auto root = universe_.unwrap()->getRootLevel();
		if (root == nullptr and not level_.has_value()) {
			return None;
		}

		auto* const level = level_.has_value() ? std::addressof(level_.value()) : root.get();

		if (level->domain() == engine::acs::volatileDomain) {
			IM_CORE_ERROR("Cannot spawn actors: no handle domain is left for the level.");
			return None;
		}

		auto actors = actorRegistry().createActors(class_, count_, level->domain());
		for (size_t index = 0uLL; index < actors.size(); ++index) {
			init_(*actors[index], index);
		}
		// Already in the level's domain, so addActor mounts without relocating.
		Vector<ActorRef<>> refs {};
		refs.reserve(actors.size());
		for (auto& actor : actors) {
			auto mounted = ActorRef<>::of(level->addActor(VolatileActor<> { ::hg::move(actor) }));
			// Invariant: SpawnActors only instantiates archetype classes, so every mounted actor has a handle.
			::hg::assertrt([&mounted] { return mounted.has_value(); });
			refs.emplace_back(mounted.value());
		}
		return Some(::hg::move(refs));
	}
}
