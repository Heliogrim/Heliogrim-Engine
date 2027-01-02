#include <Engine.Common/Algo/Copy.hpp>

/**/

#include "SceneScope.hpp"

import Editor.UI.Main;
import Engine.ACS;
import Engine.Common;
import Engine.Core;
import Engine.Level;
import std;

using namespace hg::editor::agent;
using namespace hg::engine;
using namespace hg;

Opt<SceneScope> hg::editor::agent::readScene() {

	const auto ui = editor::EditorUI::getEditorUI();
	if (not ui.has_value()) {
		return None;
	}

	const auto instance = ui->getEditorModel().scene.instance.value();
	auto scope = SceneScope {};

	if (const auto* const universe = std::get_if<nmpt<core::Universe>>(&instance);
		universe != nullptr && *universe != nullptr) {
		TransformTo((*universe)->getLevels(), std::back_inserter(scope.levels), [](const auto& level_) {
			return level_.get();
		});

	} else if (const auto* const level = std::get_if<nmpt<core::Level>>(&instance);
		level != nullptr && *level != nullptr) {
		scope.levels.push_back(level->get());

	} else if (const auto* const actor = std::get_if<nmpt<Actor>>(&instance);
		actor != nullptr && *actor != nullptr) {
		scope.single = actor->get();
		if (const auto owner = scope.single->getLevel(); owner.has_value()) {
			scope.levels.push_back(std::addressof(*owner));
		}

	} else {
		return None;
	}

	return scope;
}

Vector<ptr<Actor>> hg::editor::agent::actorsOf(ref<const SceneScope> scope_) {

	auto actors = Vector<ptr<Actor>> {};
	if (scope_.single != nullptr) {
		actors.push_back(scope_.single);
		return actors;
	}

	for (const auto level : scope_.levels) {
		CopyTo(level->getActors(), std::back_inserter(actors));
	}
	return actors;
}
