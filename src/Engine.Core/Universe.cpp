import Engine.Core;
import Engine.Level;
import Engine.Scene;

using namespace hg::engine::core;
using namespace hg;

engine::core::Universe::Universe(mref<uptr<scene::SceneBase>> scene_, mref<DenseSet<Arci<core::Level>>> levels_) :
	_scene(std::move(scene_)),
	_levels(std::move(levels_)) {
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
		::hg::assertd(false);// A removed universe accepts no levels.
		return;
	}

	_levels.emplace(clone(level_));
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
	_levels.erase(level_);
	uncommitLevel(*keepAlive.get());
}
