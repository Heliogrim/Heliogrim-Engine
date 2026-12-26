#include "SceneHierarchyRows.hpp"

#include "../../Property/PropertyTarget.hpp"

import Engine.ACS;
import Engine.Common;
import std;

using namespace hg::editor::ui::service;
using namespace hg::editor::ui;
using namespace hg::engine::acs;
using namespace hg;

SceneHierarchyKey service::hierarchyKeyOf(ref<const ComponentKey> key_) noexcept {
	return { key_.actor, key_.serial };
}

ref<const Vector<SceneHierarchyRow>> SceneHierarchyRows::collect(
	std::span<const ptr<Actor>> actors_,
	std::span<const SceneHierarchyKey> expanded_,
	ref<const ComponentKey> selected_
) {
	/* By uid, the order of a level's actors changes on a removal. */
	_actors.clear();
	for (auto* const actor : actors_) {
		_actors.emplace_back(service::keyOf(nmpt<const Actor> { actor }), actor);
	}
	std::ranges::sort(_actors, {}, [](const auto& entry_) { return entry_.first.actor; });

	/**/

	_count = 0uLL;
	for (const auto& [key, actor] : _actors) {
		const auto root = actor->getRootComponent();
		auto& row = appendRow(key, 0u, root.has_value(), expanded_, selected_);

		if (actor->label().text.empty()) {
			const auto guid = actor->guid();
			row.label.clear();
			std::format_to(std::back_inserter(row.label), R"(Actor << {}-{}-{}-{} >>)", guid.pre, guid.c0, guid.c1, guid.post);

		} else {
			row.label = actor->label().text;
		}

		if (row.expanded) {
			appendComponent(*actor, std::addressof(root.value()), 1u, expanded_, selected_);
		}
	}

	_rows.resize(_count);
	return _rows;
}

void SceneHierarchyRows::appendComponent(
	ref<const Actor> actor_,
	ptr<const HierarchyComponent> component_,
	const u32 depth_,
	std::span<const SceneHierarchyKey> expanded_,
	ref<const ComponentKey> selected_
) {
	/* Not selectComponents(), it returns a new array. */
	// shortcut: the scan is quadratic in the components of an expanded actor, sort them by parent once an actor has thousands.
	const auto first = _siblings.size();
	for (auto* const child : actor_.getComponents()) {
		if (child->getParentComponent() == component_) {
			_siblings.push_back(child);
		}
	}
	const auto last = _siblings.size();

	auto& row = appendRow(service::keyOf(nmpt<const HierarchyComponent> { component_ }), depth_, first != last, expanded_, selected_);

	if (component_->label().text.empty()) {
		row.label.clear();
		std::format_to(std::back_inserter(row.label), R"(Component << {} >>)", component_->getTypeId().data);

	} else {
		row.label = component_->label().text;
	}

	if (row.expanded) {
		std::ranges::sort(
			_siblings.begin() + static_cast<std::ptrdiff_t>(first),
			_siblings.end(),
			{},
			[](const auto* const sibling_) { return sibling_->serial(); }
		);

		/* By index, the recursion grows the buffer. */
		for (auto i = first; i < last; ++i) {
			appendComponent(actor_, _siblings[i], depth_ + 1u, expanded_, selected_);
		}
	}

	_siblings.resize(first);
}

ref<SceneHierarchyRow> SceneHierarchyRows::appendRow(
	ref<const ComponentKey> key_,
	const u32 depth_,
	const bool hasChildren_,
	std::span<const SceneHierarchyKey> expanded_,
	ref<const ComponentKey> selected_
) {
	if (_count == _rows.size()) {
		_rows.emplace_back();
	}

	auto& row = _rows[_count++];
	row.key = key_;
	row.depth = depth_;
	row.hasChildren = hasChildren_;
	row.expanded = hasChildren_ && std::ranges::binary_search(expanded_, hierarchyKeyOf(key_));
	/* A default key selects nothing. */
	row.selected = selected_.actor != invalidUid && sameSubject(key_, selected_);
	return row;
}
