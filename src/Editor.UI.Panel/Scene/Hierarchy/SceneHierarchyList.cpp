#include "SceneHierarchyList.hpp"

#include "SceneHierarchyController.hpp"

import Editor.UI.Main;
import Editor.UI.Service;
import Engine.Input;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

SceneHierarchyList::SceneHierarchyList(ref<SceneHierarchyController> controller_, sptr<source_type> source_) :
	_controller(std::addressof(controller_)),
	_source(::hg::move(source_)) {}

SceneHierarchyList::~SceneHierarchyList() = default;

ref<const sptr<SceneHierarchyList::source_type>> SceneHierarchyList::source() const noexcept {
	return _source;
}

void SceneHierarchyList::detach() noexcept {
	_controller = nullptr;
}

EventReply SceneHierarchyList::invokeOnMouseButtonDown(ref<const MouseEvent> event_) {
	auto reply = uikit::VScrollBox::invokeOnMouseButtonDown(event_);
	if (reply.isConsumed() || event_._button != 0x1 || _controller == nullptr) {
		return reply;
	}

	const auto point = math::vec2 { static_cast<float>(event_._pointer.x), static_cast<float>(event_._pointer.y) };
	const auto count = std::min<std::size_t>(children()->size(), _source->count());
	for (auto idx = std::size_t { 0u }; idx < count; ++idx) {
		const auto& state = (*(children()->begin() + static_cast<std::ptrdiff_t>(idx)))->getLayoutState();
		const auto local = point - state.layoutOffset;
		if (local.x >= 0.F && local.y >= 0.F && local.x < state.layoutSize.x && local.y < state.layoutSize.y) {
			selectRow(idx);
			return EventResponse::eConsumed;
		}
	}

	return reply;
}

EventReply SceneHierarchyList::invokeOnKeyDown(ref<const KeyboardEvent> event_) {
	const auto count = static_cast<std::size_t>(_source->count());
	if (_controller == nullptr || count == 0u) {
		return uikit::VScrollBox::invokeOnKeyDown(event_);
	}

	auto& model = _controller->getModel();
	const auto at = selectedIndex();

	if (event_._key == engine::input::key::up) {
		if (at < count && at > 0u) {
			selectRow(at - 1u);
		}

	} else if (event_._key == engine::input::key::down) {
		/* As the tree view does, the first press without a selection goes to the last row. */
		if (at >= count) {
			selectRow(count - 1u);

		} else if (at + 1u < count) {
			selectRow(at + 1u);
		}

	} else if (event_._key == engine::input::key::right && at < count) {
		const auto key = _source->key(at);
		if (_source->item(at).hasChildren && not model.isExpanded(key)) {
			model.toggle(key);

		} else if (at + 1u < count) {
			selectRow(at + 1u);
		}

	} else if (event_._key == engine::input::key::left && at < count) {
		const auto key = _source->key(at);
		const auto depth = _source->item(at).depth;
		if (_source->item(at).hasChildren && model.isExpanded(key)) {
			model.toggle(key);

		} else {
			/* The parent row, or the previous root row for a root row. */
			const auto target = depth > 0u ? depth - 1u : 0u;
			for (auto idx = at; idx > 0u; --idx) {
				if (_source->item(idx - 1u).depth == target) {
					selectRow(idx - 1u);
					break;
				}
			}
		}
	}

	return uikit::VScrollBox::invokeOnKeyDown(event_);
}

std::size_t SceneHierarchyList::selectedIndex() const {
	const auto selected = service::hierarchyKeyOf(_controller->getSelected());
	const auto count = static_cast<std::size_t>(_source->count());
	for (auto idx = std::size_t { 0u }; idx < count; ++idx) {
		if (_source->key(idx) == selected) {
			return idx;
		}
	}
	return count;
}

void SceneHierarchyList::selectRow(const std::size_t index_) {
	_controller->select(_source->item(index_).key);

	if (index_ < children()->size()) {
		const auto& state = (*(children()->begin() + static_cast<std::ptrdiff_t>(index_)))->getLayoutState();
		scrollTo(state.layoutOffset, state.layoutSize);
	}
}
