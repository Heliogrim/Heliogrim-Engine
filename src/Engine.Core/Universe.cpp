import Engine.Cell;
import Engine.Core;
import Engine.Level;
import Engine.Scene;

using namespace hg::engine::core;
using namespace hg;

engine::core::Universe::Universe(mref<uptr<scene::SceneBase>> scene_, mref<DenseSet<Arci<core::Level>>> levels_) :
	_scene(std::move(scene_)),
	_levels(std::move(levels_)) {
	_cellStreaming = make_uptr<cell::CellStreaming>(*this, cell::CellManifest {});
	/**/
	for (const auto& level : _levels) {
		if (level->isRootLike()) {
			_rootLevel = Some(level);
			break;
		}
	}
	::hg::assertrt(_rootLevel.has_value());
}

engine::core::Universe::~Universe() {
	teardown();
}

void engine::core::Universe::teardown() {
	for (auto& level : _levels) {
		uncommitLevel(*level.get());
	}
	_cellStreaming.reset();
	_rootLevel.reset();
	_levels.clear();
}

void engine::core::Universe::publishActors(std::span<const ptr<Actor>> actors_) {

	const auto ctx = _scene->registerContext();
	for (auto* const actor : actors_) {
		if (actor != nullptr) {
			actor->registerComponents(*this, *ctx.get());
		}
	}
}

nmpt<engine::scene::SceneBase> engine::core::Universe::getScene() const noexcept {
	return _scene.get();
}

bool engine::core::Universe::destroyCellMember(const nmpt<Actor> actor_) const {
	return _cellStreaming != nullptr && _cellStreaming->destroyMember(actor_);
}

ref<engine::cell::CellStreaming> engine::core::Universe::getCellStreaming() const noexcept {
	::hg::assertd(_cellStreaming != nullptr);
	return *_cellStreaming;
}

bool engine::core::Universe::hasCellStreaming() const noexcept {
	return _cellStreaming != nullptr;
}

void engine::core::Universe::commitLevel(ref<core::Level> level_) {

	level_.setOwnerUniverse(Some<ref<Universe>>(*this));
	publishActors(level_.getActors());
}

void engine::core::Universe::uncommitLevel(ref<core::Level> level_) {

	auto& ctx = _scene->registerContext().load<>();

	for (auto actor : level_.getActors()) {
		// TODO: unregister actors and components from scene
		actor->unregisterComponents(ctx);
	}

	level_.setOwnerUniverse(None);
}

void engine::core::Universe::addLevel(mref<Arci<core::Level>> level_) {
	if (not _rootLevel.has_value()) {
		/* A removed universe accepts no levels; a late async loader may still call this. */
		return;
	}

	_levels.emplace(clone(level_));
	if (_cellStreaming != nullptr) {
		_cellStreaming->adoptLevel(*level_);
	}
	commitLevel(*level_);
}

std::span<const Arci<engine::core::Level>> engine::core::Universe::getLevels() const noexcept {
	return _levels.values();
}

Arci<engine::core::Level> engine::core::Universe::getRootLevel() const noexcept {
	return _rootLevel.has_value() ? *_rootLevel : Arci<core::Level> {};
}

void engine::core::Universe::removeLevel(cref<Arci<core::Level>> level_) {
	::hg::assertrt(level_ != _rootLevel);

	const auto keepAlive = clone(level_);
	if (_cellStreaming != nullptr) {
		_cellStreaming->destroyLevelMembers(*keepAlive);
	}
	_levels.erase(level_);
	uncommitLevel(*keepAlive.get());
}
