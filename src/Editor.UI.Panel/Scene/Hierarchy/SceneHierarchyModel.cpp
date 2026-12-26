#include "SceneHierarchyModel.hpp"

import Engine.ACS;
import Engine.Core;
import Engine.Level;
import Heliogrim.Actors;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

struct SceneHierarchyModel::State {
	ref<EditorUiModel> editor;
	SceneHierarchyClaim claim;

	/* Sorted. */
	Vector<key_type> expanded {};
	Signal<u32> revision {};

	/* The buffers are kept, so that a steady poll does not allocate. */
	service::SceneHierarchyRows rows {};
	Vector<ptr<engine::core::Level>> levels {};
	Vector<ptr<Actor>> actors {};
	ptr<Actor> single = nullptr;
	ptr<const Vector<row_type>> last = nullptr;

	[[nodiscard]] ref<const Vector<row_type>> collect();

	/* Claims the levels from the index on and reads while it holds all of them. */
	[[nodiscard]] bool readClaimed(const std::size_t index_);

	void read();
};

SceneHierarchyModel::SceneHierarchyModel(ref<EditorUiModel> editor_, mref<SceneHierarchyClaim> claim_) :
	_state(make_sptr<State>(editor_, ::hg::move(claim_))) {}

SceneHierarchyModel::~SceneHierarchyModel() = default;

sptr<ListSource<SceneHierarchyModel::key_type, SceneHierarchyModel::row_type>> SceneHierarchyModel::rows() const {
	auto collect = [state = _state]() -> ref<const Vector<row_type>> { return state->collect(); };
	/* The scene, the selection and the expanded keys only trigger, the poll reads them itself. */
	auto list = poll(::hg::move(collect), PollRate::eHz4)
		| combine(
			_state->editor.scene.instance.source(),
			[](ref<const Vector<row_type>> rows_, const auto&) -> ref<const Vector<row_type>> { return rows_; }
		)
		| combine(
			_state->editor.scene.selected.source(),
			[](ref<const Vector<row_type>> rows_, ref<const engine::acs::ComponentKey>) -> ref<const Vector<row_type>> { return rows_; }
		)
		| combine(
			_state->revision.source(),
			[](ref<const Vector<row_type>> rows_, ref<const u32>) -> ref<const Vector<row_type>> { return rows_; }
		);

	return listOf(
		::hg::move(list),
		[](ref<const row_type> row_) { return service::hierarchyKeyOf(row_.key); }
	);
}

void SceneHierarchyModel::toggle(ref<const key_type> key_) {
	auto& expanded = _state->expanded;
	const auto at = std::ranges::lower_bound(expanded, key_);
	if (at != expanded.end() && *at == key_) {
		expanded.erase(at);

	} else {
		expanded.insert(at, key_);
	}
	_state->revision.set(_state->revision.value() + 1u);
}

bool SceneHierarchyModel::isExpanded(ref<const key_type> key_) const noexcept {
	return std::ranges::binary_search(_state->expanded, key_);
}

ref<const Vector<SceneHierarchyModel::row_type>> SceneHierarchyModel::State::collect() {
	// shortcut: actors changed by a task that holds no claim are not covered and a shown actor without a level is
	// read without a claim, read a published snapshot once the level offers one
	// shortcut: members of streamed cells are not listed, their list has no safe read yet
	static const Vector<row_type> empty {};

	levels.clear();
	single = nullptr;
	const auto& instance = editor.scene.instance.value();
	if (instance.is<nmpt<engine::core::Universe>>()) {
		const auto universe = instance.as<nmpt<engine::core::Universe>>();
		if (universe != nullptr) {
			for (const auto& level : universe->getLevels()) {
				levels.push_back(level.get());
			}
		}

	} else if (instance.is<nmpt<engine::core::Level>>()) {
		const auto level = instance.as<nmpt<engine::core::Level>>();
		if (level != nullptr) {
			levels.push_back(level.get());
		}

	} else if (instance.is<nmpt<Actor>>()) {
		const auto actor = instance.as<nmpt<Actor>>();
		if (actor != nullptr) {
			single = actor.get();
			if (actor->getLevel().has_value()) {
				levels.push_back(std::addressof(*actor->getLevel()));
			}
		}
	}

	if (not readClaimed(0u)) {
		return last != nullptr ? *last : empty;
	}

	return *last;
}

bool SceneHierarchyModel::State::readClaimed(const std::size_t index_) {
	if (not claim || index_ >= levels.size()) {
		read();
		return true;
	}

	auto inner = false;
	const auto next = [this, index_, &inner] { inner = readClaimed(index_ + 1u); };
	return claim(reinterpret_cast<std::uintptr_t>(levels[index_]), next) && inner;
}

void SceneHierarchyModel::State::read() {
	actors.clear();
	if (single != nullptr) {
		actors.push_back(single);

	} else {
		for (const auto level : levels) {
			for (const auto& actor : level->getActors()) {
				actors.push_back(actor);
			}
		}
	}

	last = std::addressof(rows.collect({ actors.data(), actors.size() }, expanded, editor.scene.selected.value()));

	/* Forget the keys of actors which are gone. */
	std::erase_if(
		expanded,
		[this](ref<const key_type> key_) {
			return std::ranges::none_of(*last, [&](ref<const row_type> row_) { return row_.key.actor == key_.first; });
		}
	);
}
