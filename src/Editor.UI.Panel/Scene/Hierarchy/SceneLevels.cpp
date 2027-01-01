#include "SceneLevels.hpp"

import Engine.Core;
import Engine.Level;
import std;

using namespace hg;

void hg::editor::ui::collectLevels(ref<const EditorUiModel> editor_, ref<Vector<ptr<engine::core::Level>>> levels_) {
	levels_.clear();

	const auto& instance = editor_.scene.instance.value();
	if (instance.is<nmpt<engine::core::Universe>>()) {
		const auto universe = instance.as<nmpt<engine::core::Universe>>();
		if (universe != nullptr) {
			for (const auto& level : universe->getLevels()) {
				levels_.push_back(level.get());
			}
		}

	} else if (instance.is<nmpt<engine::core::Level>>()) {
		const auto level = instance.as<nmpt<engine::core::Level>>();
		if (level != nullptr) {
			levels_.push_back(level.get());
		}
	}
}

void hg::editor::ui::collectActors(
	const std::span<const ptr<engine::core::Level>> levels_,
	ref<Vector<ptr<Actor>>> actors_
) {
	actors_.clear();
	for (const auto level : levels_) {
		for (const auto& actor : level->getActors()) {
			actors_.push_back(actor);
		}
	}
}

bool hg::editor::ui::readClaimed(
	ref<const SceneHierarchyClaim> claim_,
	const std::span<const ptr<engine::core::Level>> levels_,
	const FnRef<void()> read_
) {
	if (not claim_ || levels_.empty()) {
		read_();
		return true;
	}

	auto inner = false;
	const auto next = [&] { inner = readClaimed(claim_, levels_.subspan(1uz), read_); };
	return claim_(reinterpret_cast<std::uintptr_t>(levels_.front()), next) && inner;
}
