module;
#include <Engine.Common/__macro.hpp>

module Engine.Level;

import Engine.ACS;
import Engine.Assets;
import Engine.Assets.Type;
import Engine.Common;
import Engine.Core;
import Engine.Logging;
import Engine.Scene;
import Engine.Serialization;

using namespace hg::engine::serialization;
using namespace hg::engine::core;
using namespace hg;

/**/

constexpr static auto level_root_bounding = ::hg::math::Bounding { math::vec3_zero, math::vec3_inf, math::vec3_inf.x };

/**/

namespace {
	[[nodiscard]] ref<engine::acs::Registry> actorRegistry() noexcept {
		return *engine::ActorModule::get()->getRegistry();
	}
}

/**/

// Members of declarations that stay attached to the global module.
extern "C++" {
	engine::core::Level::Level(mref<LevelGuid> guid_) noexcept :
		_guid(::hg::move(guid_)) {}

	engine::core::Level::Level(ref<const assets::LevelAsset> asset_) noexcept :
		_guid(asset_.getAssetGuid()) {}

	engine::core::Level::~Level() {
		for (const auto actor : _actors) {
			VolatileActor<>::destroy(actor);
		}
		_actors.clear();
	}

	void engine::core::Level::setBounding(cref<math::Bounding> bounding_) noexcept {
		_bounding = bounding_;
	}

	void engine::core::Level::setOwnerUniverse(mref<Opt<ref<engine::core::Universe>>> owner_) {
		_universe = ::hg::move(owner_);
	}

	void engine::core::Level::markUnknownData() noexcept {
		_unknownData = true;
	}

	bool engine::core::Level::isRootLike() const noexcept {
		return _bounding.center() == level_root_bounding.center() &&
			_bounding.extent() == level_root_bounding.extent();
	}

	ref<const LevelGuid> engine::core::Level::guid() const noexcept {
		return _guid;
	}

	ref<const AssetGuid> engine::core::Level::assetGuid() const noexcept {
		return reinterpret_cast<ref<const AssetGuid>>(_guid);
	}

	cref<math::Bounding> engine::core::Level::getBounding() const noexcept {
		return _bounding;
	}

	Opt<ref<engine::core::Universe>> engine::core::Level::getUniverse() const noexcept {
		return _universe;
	}

	bool engine::core::Level::carriesUnknownData() const noexcept {
		return _unknownData;
	}

	engine::acs::DomainId engine::core::Level::domain() {
		// `_domain` is only a hint; the registry frees emptied domains.
		if (_domain == acs::volatileDomain || not actorRegistry().hasDomain(_domain)) {
			_domain = actorRegistry().acquireDomain();
		}
		return _domain;
	}

	ptr<Actor> engine::core::Level::addActor(mref<VolatileActor<>> actor_) {

		auto* const actor = homeActor(::hg::move(actor_));
		if (actor != nullptr && not _universe.is_null()) [[likely]] {
			_universe->publishActors(std::span<const ptr<Actor>> { &actor, 1uz });
		}
		return actor;
	}

	bool engine::core::Level::destroyActor(const nmpt<Actor> actor_) {
		if (not _actors.contains(actor_.get())) [[unlikely]] {
			// Only the level a cell member is homed in may destroy it.
			return not _universe.is_null() && _universe->hasCellStreaming() && actor_->getLevel().address() == this && _universe->destroyCellMember(actor_);
		}

		const auto attachedTo = actor_->getUniverse();
		if (attachedTo != None) {
			actor_->unregisterComponents(*attachedTo->getScene()->registerContext());
		}

		_actors.erase(actor_.get());
		actor_->setOwnerLevel(None);

		VolatileActor<>::destroy(actor_.get());
		return true;
	}

	std::span<const owner_ptr<Actor>> engine::core::Level::getActors() const noexcept {
		return std::span { _actors.values() };
	}

	ptr<Actor> engine::core::Level::homeActor(mref<VolatileActor<>> actor_) {

		auto* actor = actor_.get();
		const auto home = domain();
		if (home == acs::volatileDomain) {
			// Every domain id is taken: no key can be issued, the caller keeps the actor.
			IM_CORE_ERROR("Level cannot mount an actor: no handle domain is left.");
			return nullptr;
		}

		actor = actorRegistry().moveActor(actor, home);
		if (actorRegistry().handleOf(*actor).domain() != home) {
			// Domain full: nothing moved, the caller keeps the actor.
			return nullptr;
		}

		std::ignore = actor_.release();

		_actors.emplace(actor);
		actor->setOwnerLevel(Some(*this));
		return actor;
	}
}

Arci<engine::core::Level> engine::core::make_root_like_level() {
	auto level = Arci<engine::core::Level>::create(generate_level_guid());
	level->setBounding(level_root_bounding);
	return level;
}

Result<void, engine::diag::Diagnostics> engine::core::checkSaveAllowed(ref<const Level> level_) {

	Vector<String> notes {};
	if (level_.carriesUnknownData()) {
		notes.emplace_back("level " + encodeGuid4228(level_.guid()) + ": records were skipped on load");
	}
	const auto serial = engine::SerializationModule::get();
	for (const auto actor : level_.getActors()) {
		const auto subject = "level " + encodeGuid4228(level_.guid()) + " / actor " + encodeGuid4228(actor->guid());
		if (actor->carriesUnknownData()) {
			notes.push_back(subject + ": fields or components were not understood on load");
		}

		const auto noteDangling = [&notes, &subject](const Opt<String>& field_) {
			if (field_.has_value()) {
				notes.push_back(subject + " / " + *field_ + ": target is gone");
			}
		};

		const auto actorScheme = serial->getActorScheme(actor->getMetaClass()->typeId());
		if (actorScheme.has_value() && actorScheme->findDanglingRef != nullptr) {
			noteDangling(actorScheme->findDanglingRef(*actor));
		}

		// An archetype actor's scheme covers its components.
		if (actor->getArchetype() != nullptr) {
			continue;
		}

		for (const auto* const component : actor->getComponents()) {
			const auto scheme = serial->getComponentScheme(component->getMetaClass()->typeId());
			if (scheme.has_value() && scheme->findDanglingRef != nullptr) {
				noteDangling(scheme->findDanglingRef(*component));
			}
		}
	}

	if (notes.empty()) {
		return {};
	}

	engine::diag::Diagnostic refusal = engine::diag::Diagnostic::error(
		engine::serialization::codes::ser("save-refused"),
		"level holds data that saving would drop"
	);
	for (auto& note : notes) {
		refusal.addNote(::hg::move(note));
	}

	engine::diag::Diagnostics out {};
	out.emplace_back(::hg::move(refusal));
	return Unexpected<engine::diag::Diagnostics> { ::hg::move(out) };
}

Result<Arci<engine::core::Level>, engine::diag::Diagnostics> engine::core::loadLevel(
	ref<engine::resource::Archive> archive_,
	const StringView url_,
	ref<engine::diag::DiagnosticSink> sink_,
	mref<Arci<engine::core::Level>> into_
) {
	auto ctx = LoadContext { static_cast<u64>(std::max(archive_.totalSize(), 0LL)), String { url_ } };
	const auto valid = validate(archive_, 0LL, ctx).has_value();
	archive_.seek(0LL);

	auto level = into_ != nullptr ? ::hg::move(into_) : make_root_like_level();
	if (valid) {
		const auto root = RootScopedSlot { archive_, ScopedSlotStateFlag::eClean, &ctx };
		const auto kind = classifyRoot(root, ctx);
		if (kind == RootKind::eRecord) {
			access::Structure<engine::core::Level>::hydrate(root.asStruct(), *level);

		} else if (kind.has_value()) {
			ctx.fail(ReadError { ReadError::Kind::eMalformed, root.slot()->getState().offset, 0LL, "level root must be a record" });
		}
	}

	auto finished = ctx.finish(sink_, std::format("while loading level '{}'", url_));
	if (not finished.has_value()) {
		// finish hands errors back without emitting them; the boundary reports them.
		for (const auto& diagnostic : finished.error()) {
			sink_.emit(engine::diag::Diagnostic { diagnostic });
		}
		return Unexpected<engine::diag::Diagnostics> { ::hg::move(finished.error()) };
	}

	return level;
}
