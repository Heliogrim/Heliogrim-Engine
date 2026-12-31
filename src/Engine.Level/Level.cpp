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
import Engine.Serialization.Structures;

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

	/* Validates the archive and hands its root record to `read_`; false if there is none or `read_` refuses it. */
	[[nodiscard]] bool readLevelRecord(ref<engine::resource::Archive> archive_, ref<LoadContext> ctx_, const auto& read_);

	/* Emits everything the context collected; the errors are returned too. */
	[[nodiscard]] Result<void, engine::diag::Diagnostics> finishLoad(
		ref<LoadContext> ctx_,
		const StringView url_,
		ref<engine::diag::DiagnosticSink> sink_
	);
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
	auto level = into_ != nullptr ? ::hg::move(into_) : make_root_like_level();
	std::ignore = readLevelRecord(
		archive_,
		ctx,
		[&level](ref<const StructScopedSlot> record_) {
			access::Structure<engine::core::Level>::hydrate(record_, *level);
			return true;
		}
	);

	auto finished = finishLoad(ctx, url_, sink_);
	if (not finished.has_value()) {
		return Unexpected<engine::diag::Diagnostics> { ::hg::move(finished.error()) };
	}

	return level;
}

Result<void, engine::diag::Diagnostics> engine::core::loadLevelCopies(
	const std::span<const LevelSource> sources_,
	ref<acs::FreshGuids> guids_,
	ref<engine::diag::DiagnosticSink> sink_
) {
	// A staged level keeps the address of its context.
	auto contexts = std::deque<LoadContext> {};
	auto load = LevelLoad {};
	auto staged = true;
	for (const auto& source : sources_) {
		auto& ctx = contexts.emplace_back(static_cast<u64>(std::max(source.archive.totalSize(), 0LL)), String { source.url });
		ctx.setFreshGuids(std::addressof(guids_));
		staged = readLevelRecord(
			source.archive,
			ctx,
			[&load, &source](ref<const StructScopedSlot> record_) { return load.stage(record_, source.into); }
		) && staged;
	}

	if (staged) {
		load.commit();
	}

	auto errors = engine::diag::Diagnostics {};
	for (auto index = 0uz; index < contexts.size(); ++index) {
		auto finished = finishLoad(contexts[index], sources_[index].url, sink_);
		if (not finished.has_value()) {
			errors.append_range(::hg::move(finished.error()));
		}
	}

	if (not staged) {
		return Unexpected<engine::diag::Diagnostics> { ::hg::move(errors) };
	}

	return {};
}

/**/

// Members of declarations that stay attached to the global module.
extern "C++" {
	bool LevelLoad::stage(ref<const StructScopedSlot> record_, ref<Level> target_) {
		access::Structure<math::Bounding>::hydrate(record_.getStructSlot("bounding"), target_._bounding);

		/**/

		const auto sequence = record_.getRecordSlot(Symbols::Components).asSeq();
		const auto count = sequence.getRecordCount();
		if (count < 0LL) {
			// getRecordCount latched the malformed sequence on the load context.
			return false;
		}

		const auto serial = engine::SerializationModule::get();
		auto& registry = *engine::ActorModule::get()->getRegistry();

		const auto& root = record_.slot()->getState().root;
		const auto ctx = root != nullptr ? root->context : nullptr;
		const auto failed = [&ctx] { return ctx != nullptr && ctx->failed(); };

		// Spec §3.4: actors are staged and only committed when the whole load succeeded; dropping them destroys them.
		auto staged = Staged { std::addressof(target_), ctx };
		const auto fresh = ctx != nullptr ? ctx->freshGuids() : nullptr;
		const auto isLive = [&registry, &fresh](const auto& stored_) {
			return registry.contains(fresh != nullptr ? fresh->assign(stored_) : stored_);
		};
		// A contextless load drops `fail`, so the rejection is tracked here as well.
		bool rejected = false;

		// References are bound once every actor of the load has its home.
		const auto outerPending = ctx != nullptr ? ctx->pendingRefs() : nullptr;
		if (ctx != nullptr) {
			ctx->setPendingRefs(std::addressof(staged.pending));
		}

		for (s64 idx = 0; idx < count && not failed(); ++idx) {

			auto record = sequence.getRecordSlot(idx);
			const auto actor = record.asStruct();

			type_id actorTypeId {};
			actor.getSlot<u64>(Symbols::Type) >> actorTypeId.data;

			auto fnSet = serial->getActorScheme(actorTypeId);
			if (not fnSet.has_value()) {
				actor.warn(ReadError::Kind::eUnknownType, "actor type has no scheme; actor skipped");
				target_.markUnknownData();
				continue;
			}

			// R12: an identity appears once per load and never aliases a live actor.
			const auto guid = get_guid_slot<ActorGuid>(actor);
			if (_actors.contains(guid) || isLive(guid)) {
				actor.slot()->fail(
					ReadError::Kind::eDuplicateIdentity,
					actor.slot()->getState().offset,
					0LL,
					"actor guid duplicates another actor of this load or a live actor"
				);
				rejected = true;
				break;
			}

			_actors.emplace(guid);

			// R12 for component guids; archetype actors store their components as a struct, so only a seq is scanned.
			const auto components = actor.getRecordSlot(Symbols::Components).asSeq();
			if (components.slot()->getSlotHeader().type == StructureSlotType::eSeq) {
				const auto componentCount = components.getRecordCount();
				for (s64 cdx = 0; cdx < componentCount && not rejected; ++cdx) {
					const auto component = components.getRecordSlot(static_cast<u64>(cdx)).asStruct();
					if (not component.hasRecordSlot(Symbols::Guid)) {
						// The component scheme reports the missing guid.
						continue;
					}

					const auto componentGuid = get_guid_slot<ComponentGuid>(component);
					if (_components.contains(componentGuid) || isLive(componentGuid)) {
						component.slot()->fail(
							ReadError::Kind::eDuplicateIdentity,
							component.slot()->getState().offset,
							0LL,
							"component guid duplicates another component of this load or a live component"
						);
						rejected = true;
					}

					_components.emplace(componentGuid);
				}
				if (rejected) {
					break;
				}
			}

			staged.pending.setOwner(static_cast<u32>(staged.actors.size()));
			const auto mark = staged.pending.size();

			auto re = fnSet->deserialize(record, std::addressof(registry));
			if (re == nullptr) {
				staged.pending.truncate(mark);
				// Malformed or unknown actor record (reported on the load context); a save would drop it.
				target_.markUnknownData();
				continue;
			}

			staged.actors.emplace_back(VolatileActor<> { ::hg::move(re) });
		}

		// Only deserialization collects, and the list must not outlive this load.
		if (ctx != nullptr) {
			ctx->setPendingRefs(outerPending);
		}

		if (rejected || failed()) {
			return false;
		}

		if (record_.reportUnreadKeys()) {
			target_.markUnknownData();
		}

		// Reading the keys again can fail as well.
		if (failed()) {
			return false;
		}

		_staged.push_back(::hg::move(staged));
		return true;
	}

	void LevelLoad::commit() {
		for (auto& [level, ctx, actors, pending, homed] : _staged) {
			homed.reserve(actors.size());
			for (auto& actor : actors) {
				auto* const home = level->homeActor(::hg::move(actor));
				if (home == nullptr) {
					// `actors` keeps the actor and destroys it; a save would drop it.
					level->markUnknownData();
				}
				homed.push_back(home);
			}
		}

		for (auto& [level, ctx, actors, pending, homed] : _staged) {
			if (ctx != nullptr && pending.size() != 0uz) {
				acs::reportUnresolved(homed, acs::resolvePending(homed, pending.entries(), ctx->freshGuids()), *ctx);
			}
		}

		for (const auto& staged : _staged) {
			if (auto universe = staged.level->getUniverse(); universe.has_value()) {
				universe->publishActors(staged.homed);
			}
		}

		_staged.clear();
	}
}

/**/

namespace {
	bool readLevelRecord(ref<engine::resource::Archive> archive_, ref<LoadContext> ctx_, const auto& read_) {
		const auto valid = validate(archive_, 0LL, ctx_).has_value();
		archive_.seek(0LL);
		if (not valid) {
			return false;
		}

		const auto root = RootScopedSlot { archive_, ScopedSlotStateFlag::eClean, &ctx_ };
		const auto kind = classifyRoot(root, ctx_);
		if (kind == RootKind::eRecord) {
			return read_(root.asStruct());
		}

		if (kind.has_value()) {
			ctx_.fail(ReadError { ReadError::Kind::eMalformed, root.slot()->getState().offset, 0LL, "level root must be a record" });
		}
		return false;
	}

	Result<void, engine::diag::Diagnostics> finishLoad(
		ref<LoadContext> ctx_,
		const StringView url_,
		ref<engine::diag::DiagnosticSink> sink_
	) {
		auto finished = ctx_.finish(sink_, std::format("while loading level '{}'", url_));
		if (not finished.has_value()) {
			// finish hands errors back without emitting them; the boundary reports them.
			for (const auto& diagnostic : finished.error()) {
				sink_.emit(engine::diag::Diagnostic { diagnostic });
			}
		}
		return finished;
	}
}
