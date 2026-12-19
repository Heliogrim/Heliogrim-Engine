#include "DockArea.hpp"

#include <Engine.Reflow.Uikit/Atom/Text.hpp>
#include <Engine.Reflow.Uikit/Atom/Layout/HorizontalLayout.hpp>
#include <Engine.Reflow.Uikit/Atom/Layout/VerticalLayout.hpp>

#include "DropMarkers.hpp"
#include "Split.hpp"

import Engine.Input;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	// shortcut: fixed popup size, take it from the theme once panels declare a preferred size.
	constexpr float popupWidth = 320.F;
	constexpr float popupHeight = 240.F;
}

DockArea::DockArea(
	ref<EventRouter> router_,
	wptr<Window> window_,
	std::function<sptr<Widget>(ref<const PanelId>)> makeContent_,
	std::function<String(ref<const PanelId>)> title_
) :
	CompoundWidget(ReflowClassList {}, nullptr),
	_router(router_),
	_window(::hg::move(window_)),
	_makeContent(::hg::move(makeContent_)),
	_title(::hg::move(title_)),
	_tree() {}

DockArea::~DockArea() {
	closePopup();
	cancelDrag();
	releaseAll();
}

string DockArea::getTag() const noexcept {
	return std::format(R"(DockArea <{:#x}>)", reinterpret_cast<u64>(this));
}

void DockArea::setTree(mref<DockTree> tree_) {
	closePopup();
	cancelDrag();
	releaseAll();
	_tree = ::hg::move(tree_);

	// A panel gone from the new tree must not come back dirty when it is reopened.
	std::erase_if(_dirty, [&](ref<const PanelId> panel_) { return not _tree.stackOf(panel_).has_value(); });

	rebuild();
}

void DockArea::setDirty(ref<const PanelId> panel_, const bool dirty_) {
	const auto it = std::ranges::find(_dirty, panel_);
	if (dirty_ && it == _dirty.end()) {
		_dirty.push_back(panel_);

	} else if (not dirty_ && it != _dirty.end()) {
		_dirty.erase(it);
	}

	for (const auto& entry : _stacks) {
		entry.second->setDirty(panel_, dirty_);
	}
}

ref<const DockTree> DockArea::tree() const {
	return _tree;
}

void DockArea::open(mref<PanelId> panel_, const Opt<u64> stack_) {
	const auto panel = ::hg::move(panel_);
	if (_tree.stackOf(panel).has_value()) {
		focusPanel(panel);
		return;
	}

	const auto stacks = _tree.stacks();
	const auto target = stack_.value_or(stacks.front());
	const auto* data = std::get_if<DockStack>(_tree.node(target));
	if (data == nullptr) {
		::hg::panic("DockArea::open: target is not a stack.");
	}

	const auto at = data->panels.empty() ? 0u : data->active + 1u;

	auto copy = panel;
	_tree.insertIntoStack(target, ::hg::move(copy), SomeVal(at));
	if (const auto stack = stackWidget(target); stack != nullptr) {
		stack->addTab(panel, _title(panel), contentFor(panel), SomeVal(at));
		stack->setDirty(panel, std::ranges::contains(_dirty, panel));

	} else {
		rebuild();
	}
	focusPanel(panel);
	changed();
}

void DockArea::close(ref<const PanelId> panel_) {
	const auto panel = panel_;
	const auto stackId = _tree.stackOf(panel);
	if (not stackId.has_value()) {
		return;
	}

	// Any structural change ends a drag; its target stack or dragged tab may be gone.
	closePopup();
	cancelDrag();

	const auto focused = focusedPanel();
	const auto wasFocused = focused.has_value() && *focused == panel;
	const auto* data = std::get_if<DockStack>(_tree.node(*stackId));
	const auto incremental = data != nullptr && data->panels.size() > 1uz;

	const auto next = _tree.remove(panel);
	std::erase(_dirty, panel);
	if (incremental) {
		if (const auto stack = stackWidget(*stackId)) {
			stack->removeTab(panel);
		}
		releaseContent(panel);

	} else {
		releaseContent(panel);
		rebuild();
	}

	if (wasFocused && next.has_value()) {
		focusPanel(*next);
	}
	changed();
}

u64 DockArea::move(ref<const PanelId> panel_, const u64 targetStack_, const DockSide side_) {
	const auto panel = panel_;
	const auto focused = focusedPanel();
	const auto wasFocused = focused.has_value() && *focused == panel;

	const auto result = _tree.move(panel, targetStack_, side_);
	rebuild();
	if (wasFocused) {
		focusPanel(panel);
	}
	changed();
	return result;
}

void DockArea::setCollapsed(ref<const PanelId> panel_, const EdgeStrip strip_) {
	const auto panel = panel_;
	_tree.setCollapsed(panel, strip_);
	rebuild();
	if (strip_ == EdgeStrip::eNone) {
		focusPanel(panel);
	}
	changed();
}

sptr<Widget> DockArea::content(ref<const PanelId> panel_) const {
	const auto it = ::hg::FindIf(_contents, [&](const auto& entry_) { return entry_.first == panel_; });
	return it != _contents.end() ? it->second : nullptr;
}

void DockArea::focusNextPanel(const bool backwards_) {
	auto active = Vector<PanelId> {};
	for (const auto& [id, stack] : _stacks) {
		if (const auto tab = stack->activeTab(); tab.has_value()) {
			active.push_back(*tab);
		}
	}
	if (active.empty()) {
		return;
	}

	const auto current = focusedPanel();
	auto index = std::numeric_limits<size_t>::max();
	if (current.has_value()) {
		if (const auto it = std::ranges::find(active, *current); it != active.end()) {
			index = static_cast<size_t>(it - active.begin());
		}
	}

	const auto count = active.size();
	size_t next;
	if (index == std::numeric_limits<size_t>::max()) {
		next = backwards_ ? count - 1uz : 0uz;

	} else {
		next = backwards_ ? (index + count - 1uz) % count : (index + 1uz) % count;
	}
	focusPanel(active[next]);
}

Opt<PanelId> DockArea::focusedPanel() const {
	const auto window = _window.lock();
	if (window == nullptr) {
		return None;
	}

	for (auto widget = window->getFocusTarget(); widget != nullptr; widget = widget->parent()) {
		const auto scope = std::dynamic_pointer_cast<FocusScope>(widget);
		if (scope == nullptr || scope->kind() != FocusScopeKind::ePanel) {
			continue;
		}

		for (const auto& [id, stack] : _stacks) {
			const auto* data = std::get_if<DockStack>(_tree.node(id));
			if (data == nullptr) {
				continue;
			}

			for (const auto& panel : data->panels) {
				if (stack->scopeOf(panel) == scope) {
					return panel;
				}
			}
		}
	}
	return None;
}

void DockArea::closeOverlays() {
	closePopup();
	cancelDrag();
}

sptr<Widget> DockArea::stripButtonOf(ref<const PanelId> panel_) const {
	for (const auto& strip : _strips) {
		if (const auto button = strip->buttonOf(panel_)) {
			return button;
		}
	}
	return nullptr;
}

sptr<Widget> DockArea::expandButton() const {
	return _expand;
}

EventReply DockArea::invokeOnKeyDown(ref<const KeyboardEvent> event_) {
	if (event_._key == input::key::escape && _drag.has_value()) {
		cancelDrag();
		return EventReply::consumed().withRelease();
	}

	if (event_._key == input::key::f6) {
		focusNextPanel((event_._modifier & input::mod::shift) != 0u);
		return EventReply::consumed();
	}

	if (input::key::lowerKey(event_._key) == input::key::w && (event_._modifier & input::mod::ctrl) != 0u &&
		(event_._modifier & ~input::mod::ctrl) == 0u) {
		if (const auto focused = focusedPanel(); focused.has_value()) {
			requestClose(*focused);
			return EventReply::consumed();
		}
	}
	return CompoundWidget::invokeOnKeyDown(event_);
}

EventReply DockArea::invokeOnMouseMove(ref<const MouseMoveEvent> event_) {
	// The capture can vanish without us (modal opened, header unmounted); the drag is then orphaned.
	if (_drag.has_value() && _router.captured() == nullptr) {
		cancelDrag();
	}
	if (_drag.has_value()) {
		updateMarkers(math::vec2 { event_._pointer.x, event_._pointer.y });
		return EventReply::handled();
	}

	return CompoundWidget::invokeOnMouseMove(event_);
}

EventReply DockArea::invokeOnMouseButtonUp(ref<const MouseEvent> event_) {
	if (_drag.has_value() && _router.captured() == nullptr) {
		cancelDrag();
	}
	if (_drag.has_value() && event_._button == ::hg::engine::input::mouse::left) {
		finishDrag(math::vec2 { static_cast<float>(event_._pointer.x), static_cast<float>(event_._pointer.y) });
		return EventReply::consumed().withRelease();
	}

	return CompoundWidget::invokeOnMouseButtonUp(event_);
}

void DockArea::detachContent(ref<const sptr<Widget>> content_) {
	if (const auto scope = std::dynamic_pointer_cast<FocusScope>(content_->parent()); scope != nullptr) {
		scope->setContent(nullptr);

	} else {
		content_->setParent(nullptr);
	}
}

sptr<Widget> DockArea::contentFor(ref<const PanelId> panel_) {
	if (const auto existing = content(panel_); existing != nullptr) {
		return existing;
	}

	auto made = _makeContent(panel_);
	if (made == nullptr) {
		::hg::panic("DockArea: makeContent returned no widget.");
	}

	_contents.emplace_back(panel_, made);
	return made;
}

void DockArea::releaseContent(ref<const PanelId> panel_) {
	const auto it = ::hg::FindIf(_contents, [&](const auto& entry_) { return entry_.first == panel_; });
	if (it == _contents.end()) {
		return;
	}

	auto entry = ::hg::move(*it);
	_contents.erase(it);
	detachContent(entry.second);
	if (onContentReleased) {
		onContentReleased(entry.first, ::hg::move(entry.second));
	}
}

void DockArea::releaseAll() {
	// All detach before any hook runs or any content is made again.
	for (const auto& entry : _contents) {
		detachContent(entry.second);
	}
	auto contents = ::hg::move(_contents);
	_contents.clear();
	for (auto& entry : contents) {
		if (onContentReleased) {
			onContentReleased(entry.first, ::hg::move(entry.second));
		}
	}
}

void DockArea::rebuild() {
	// Before the old headers die, so the capture they hold is released with the drag.
	closePopup();
	cancelDrag();
	// Must be read while the old stacks are still alive.
	const auto focused = focusedPanel();
	for (const auto& entry : _contents) {
		detachContent(entry.second);
	}
	_stacks.clear();
	_strips.clear();
	replaceSingleChild(*this, _children, nullptr);

	const auto self = wptr<DockArea> { std::static_pointer_cast<DockArea>(shared_from_this()) };
	auto root = sptr<Widget> { build(_tree.root(), self) };

	// The root always fills the area, the shell column gives the rest to the footer.
	const auto grow = [](ref<const sptr<Widget>> widget_) {
		const auto apply = [&](const auto& typed_) {
			typed_->template set<attr::BoxLayout::widthGrow>(1.F);
			typed_->template set<attr::BoxLayout::heightGrow>(1.F);
		};
		if (const auto split = std::dynamic_pointer_cast<Split>(widget_)) {
			apply(split);

		} else if (const auto tabs = std::dynamic_pointer_cast<TabStack>(widget_)) {
			apply(tabs);
		}
	};
	grow(root);

	if (not _tree.collapsedPanels().empty()) {
		sptr<EdgeStripBar> bars[3] { nullptr, nullptr, nullptr };
		for (const auto& [panel, edge] : _tree.collapsedPanels()) {
			const auto slot = edge == EdgeStrip::eLeft ? 0uz : (edge == EdgeStrip::eRight ? 1uz : 2uz);
			if (bars[slot] == nullptr) {
				bars[slot] = make_sptr<EdgeStripBar>(edge);
				_strips.push_back(bars[slot]);
			}
			const auto bar = bars[slot];
			bar->addPanel(panel, _title(panel), [self, panel, bar = wptr<EdgeStripBar> { bar }] {
				const auto area = self.lock();
				const auto strip = bar.lock();
				if (area != nullptr && strip != nullptr) {
					area->openPopup(panel, strip);
				}
			});
		}

		auto middle = make_sptr<HorizontalLayout>();
		middle->set<attr::BoxLayout::widthGrow>(1.F);
		middle->set<attr::BoxLayout::heightGrow>(1.F);
		if (bars[0] != nullptr) {
			middle->addChild(bars[0]);
		}
		middle->addChild(root);
		if (bars[1] != nullptr) {
			middle->addChild(bars[1]);
		}
		auto column = make_sptr<VerticalLayout>();
		column->set<attr::BoxLayout::widthGrow>(1.F);
		column->set<attr::BoxLayout::heightGrow>(1.F);
		column->addChild(middle);
		if (bars[2] != nullptr) {
			column->addChild(bars[2]);
		}
		root = column;
	}
	replaceSingleChild(*this, _children, root);

	// A focus target inside the dropped tree is orphaned; refocus the same panel when it is still its stack's active tab, else the active tab of the first stack.
	if (const auto window = _window.lock(); window != nullptr) {
		const auto target = window->getFocusTarget();
		if ((target == nullptr && focused.has_value()) || (target != nullptr && target->root() != window)) {
			// A panel which is no longer its stack's active tab stays hidden; do not switch tabs behind the tree's back.
			const auto stackOfFocused = focused.has_value() ? _tree.stackOf(*focused) : None;
			if (stackOfFocused.has_value()) {
				const auto& data = std::get<DockStack>(*_tree.node(*stackOfFocused));
				if (data.active < data.panels.size() && data.panels[data.active] == *focused && _tree.collapsed(*focused) == EdgeStrip::eNone) {
					focusPanel(*focused);
					return;
				}
			}

			for (const auto stackId : _tree.stacks()) {
				const auto& data = std::get<DockStack>(*_tree.node(stackId));
				if (data.active < data.panels.size() && _tree.collapsed(data.panels[data.active]) == EdgeStrip::eNone) {
					focusPanel(data.panels[data.active]);
					return;
				}
			}
		}
	}
}

sptr<Widget> DockArea::build(const u64 node_, ref<const wptr<DockArea>> self_) {
	const auto* node = _tree.node(node_);
	if (node == nullptr) {
		::hg::panic("DockArea: dock tree references a missing node.");
	}

	if (const auto* stackNode = std::get_if<DockStack>(node)) {
		auto stack = make_sptr<TabStack>(_router);
		stack->makeIcon = makeTabIcon;
		for (const auto& panel : stackNode->panels) {
			auto content = contentFor(panel);
			if (_tree.collapsed(panel) == EdgeStrip::eNone) {
				stack->addTab(panel, _title(panel), ::hg::move(content), None);
				stack->setDirty(panel, std::ranges::contains(_dirty, panel));
			}
		}
		if (stackNode->active < stackNode->panels.size() && _tree.collapsed(stackNode->panels[stackNode->active]) == EdgeStrip::eNone) {
			stack->activate(stackNode->panels[stackNode->active]);
		}

		stack->onCloseRequested = [self = self_](ref<const PanelId> panel_) {
			if (const auto area = self.lock()) {
				area->requestClose(PanelId { panel_ });
			}
		};
		stack->onActivated = [self = self_, stackId = node_](ref<const PanelId> panel_) {
			const auto area = self.lock();
			if (area == nullptr) {
				return;
			}

			const auto* current = area->_tree.node(stackId);
			const auto* data = current != nullptr ? std::get_if<DockStack>(current) : nullptr;
			if (data != nullptr && data->active < data->panels.size() && data->panels[data->active] == panel_) {
				return;
			}

			area->_tree.activate(panel_);
			area->changed();
		};

		stack->onCollapseRequested = [self = self_, stackId = node_](ref<const PanelId> panel_) {
			const auto area = self.lock();
			const auto widget = area != nullptr ? area->stackWidget(stackId) : nullptr;
			if (widget != nullptr) {
				const auto panel = panel_;
				area->setCollapsed(panel, area->nearestEdge(widget));
			}
		};

		stack->onTabDragStart = [self = self_](ref<const PanelId> panel_, const math::vec2 pointer_) {
			if (const auto area = self.lock()) {
				area->beginDrag(panel_, pointer_);
			}
		};

		_stacks.emplace_back(node_, stack);
		return stack;
	}

	const auto splitNode = std::get<DockSplit>(*node);
	auto split = make_sptr<Split>(splitNode.axis);
	for (size_t idx = 0uz; idx < splitNode.children.size(); ++idx) {
		split->addChild(build(splitNode.children[idx], self_), splitNode.fractions[idx]);
	}
	split->onResized = [self = self_, splitId = node_](std::span<const float> fractions_) {
		if (const auto area = self.lock()) {
			area->_tree.setFractions(splitId, fractions_);
			area->changed();
		}
	};
	return split;
}

sptr<TabStack> DockArea::stackWidget(const u64 stack_) const {
	const auto it = std::ranges::find_if(_stacks, [&](const auto& entry_) { return entry_.first == stack_; });
	return it != _stacks.end() ? it->second : nullptr;
}

void DockArea::focusPanel(ref<const PanelId> panel_) {
	const auto stackId = _tree.stackOf(panel_);
	const auto window = _window.lock();
	const auto stack = stackId.has_value() ? stackWidget(*stackId) : nullptr;
	if (stack == nullptr || window == nullptr) {
		return;
	}

	stack->activate(panel_);
	const auto scope = stack->scopeOf(panel_);
	if (scope == nullptr) {
		return;
	}

	auto target = scope->remembered();
	if (target == nullptr) {
		const auto inner = content(panel_);
		target = (inner != nullptr && inner->isFocusable()) ? inner : sptr<Widget> { scope };
	}
	_router.focus(window, target);
}

void DockArea::requestClose(ref<const PanelId> panel_) {
	// The caller may hand a reference into a widget which is about to be released.
	const auto panel = panel_;
	if (onCloseRequested) {
		onCloseRequested(panel);

	} else {
		close(panel);
	}
}

void DockArea::changed() {
	if (onChanged) {
		onChanged();
	}
}

Opt<u64> DockArea::stackAt(const math::vec2 point_) const {
	for (const auto& [id, stack] : _stacks) {
		const auto& layout = stack->getLayoutState();
		if (point_.x >= layout.layoutOffset.x && point_.x < layout.layoutOffset.x + layout.layoutSize.x &&
			point_.y >= layout.layoutOffset.y && point_.y < layout.layoutOffset.y + layout.layoutSize.y) {
			return id;
		}
	}
	return None;
}

void DockArea::beginDrag(ref<const PanelId> panel_, const math::vec2 pointer_) {
	// A press never moves focus; Escape only routes here through the focus path.
	focusPanel(panel_);
	_drag = panel_;
	updateMarkers(pointer_);
}

void DockArea::updateMarkers(const math::vec2 pointer_) {
	const auto target = stackAt(pointer_);
	if (target.has_value() == _markerStack.has_value() && (not target.has_value() || *target == *_markerStack)) {
		return;
	}

	removeMarkers();

	const auto window = _window.lock();
	const auto stack = target.has_value() ? stackWidget(*target) : nullptr;
	if (window == nullptr || stack == nullptr) {
		return;
	}

	const auto offset = stack->getLayoutState().layoutOffset;
	const auto size = stack->getLayoutState().layoutSize;

	auto markers = make_sptr<DropMarkers>();
	const auto unit = [](const float value_) { return ReflowUnit { .type = ReflowUnitType::eAbsolute, .value = value_ }; };
	markers->set<attr::BoxLayout::minWidth>(unit(size.x));
	markers->set<attr::BoxLayout::maxWidth>(unit(size.x));
	markers->set<attr::BoxLayout::minHeight>(unit(size.y));
	markers->set<attr::BoxLayout::maxHeight>(unit(size.y));

	auto content = sptr<Widget> { markers };
	_markerHost = make_sptr<Host>(content, offset, size);
	content->setParent(_markerHost);
	[[maybe_unused]] const auto layer = window->requestLayer(LayerBand::eDockOverlay, _markerHost);
	content->markAsPending(true, true);
	_markerStack = target;
}

void DockArea::removeMarkers() {
	_markerStack = None;
	if (_markerHost == nullptr) {
		return;
	}

	if (const auto window = _window.lock()) {
		window->dropLayer(nmpt<Host> { _markerHost.get() });
	}
	_markerHost.reset();
}

void DockArea::cancelDrag() {
	_drag = None;
	removeMarkers();
	// Release only a capture held by a widget of this area.
	for (auto held = _router.captured(); held != nullptr; held = held->parent()) {
		if (held.get() == this) {
			_router.releaseCapture();
			break;
		}
	}
}

void DockArea::openPopup(ref<const PanelId> panel_, ref<const sptr<EdgeStripBar>> strip_) {
	const auto panel = panel_;
	const auto window = _window.lock();
	const auto content = this->content(panel);
	if (window == nullptr || content == nullptr) {
		return;
	}

	closePopup();

	const auto unit = [](const float value_) { return ReflowUnit { .type = ReflowUnitType::eAbsolute, .value = value_ }; };
	auto box = make_sptr<VerticalLayout>();
	box->set<attr::BoxLayout::minWidth>(unit(popupWidth));
	box->set<attr::BoxLayout::maxWidth>(unit(popupWidth));
	box->set<attr::BoxLayout::minHeight>(unit(popupHeight));
	box->set<attr::BoxLayout::maxHeight>(unit(popupHeight));

	const auto self = wptr<DockArea> { std::static_pointer_cast<DockArea>(shared_from_this()) };
	auto expand = make_sptr<ActionButton>();
	auto label = make_sptr<Text>();
	label->setText("Expand");
	expand->addChild(label);
	expand->onClick = [self, panel] {
		if (const auto area = self.lock()) {
			area->setCollapsed(panel, EdgeStrip::eNone);
		}
	};
	box->addChild(expand);

	auto scope = make_sptr<FocusScope>(FocusScopeKind::ePanel);
	scope->setContent(content);
	box->addChild(scope);

	const auto button = strip_->buttonOf(panel);
	const auto& layout = button->getLayoutState();
	const auto side = strip_->edge() == EdgeStrip::eLeft ? PopupSide::eRight
		: (strip_->edge() == EdgeStrip::eRight ? PopupSide::eLeft : PopupSide::eAbove);
	const auto anchor = PopupAnchor { layout.layoutOffset, layout.layoutSize, side, PopupAlign::eStart };

	_expand = expand;
	_popupPanel = panel;
	const auto handle = _router.openPopup(window, box, anchor, wptr<Widget> { button }, None, [self] {
		// Outside click, Escape or router teardown: the content stays kept, only the overlay goes.
		if (const auto area = self.lock()) {
			area->dropPopup();
		}
	});
	_popup = handle;
}

void DockArea::dropPopup() {
	_popup = None;
	_expand.reset();
	if (const auto panel = std::exchange(_popupPanel, None); panel.has_value()) {
		if (const auto kept = content(*panel); kept != nullptr) {
			detachContent(kept);
		}
	}
}

void DockArea::closePopup() {
	if (not _popup.has_value()) {
		return;
	}

	// Router first: it restores focus only while the focused widget is still inside the popup; its onClosed runs dropPopup.
	const auto handle = *_popup;
	_router.closePopup(handle);
	dropPopup();
}

EdgeStrip DockArea::nearestEdge(ref<const sptr<TabStack>> stack_) const {
	const auto& area = getLayoutState();
	const auto& rect = stack_->getLayoutState();
	const auto centre = rect.layoutOffset + rect.layoutSize * 0.5F;
	const auto toLeft = centre.x - area.layoutOffset.x;
	const auto toRight = area.layoutOffset.x + area.layoutSize.x - centre.x;
	const auto toBottom = area.layoutOffset.y + area.layoutSize.y - centre.y;
	if (toRight <= toLeft && toRight <= toBottom) {
		return EdgeStrip::eRight;
	}

	return toLeft <= toBottom ? EdgeStrip::eLeft : EdgeStrip::eBottom;
}

void DockArea::finishDrag(const math::vec2 pointer_) {
	const auto panel = *_drag;
	const auto target = stackAt(pointer_);
	const auto side = target.has_value()
		? DropMarkers::hit(
			stackWidget(*target)->getLayoutState().layoutOffset,
			stackWidget(*target)->getLayoutState().layoutSize,
			pointer_
		)
		: None;
	const auto window = _window.lock();
	const auto outside = window != nullptr &&
		(pointer_.x < 0.F || pointer_.y < 0.F || pointer_.x >= window->getClientSize().x || pointer_.y >= window->getClientSize().y);

	cancelDrag();
	if (side.has_value()) {
		move(panel, *target, *side);

	} else if (outside && canTearOut && canTearOut(panel) && onTearOut) {
		onTearOut(panel, toScreen(pointer_));
	}
}

math::vec2 DockArea::toScreen(const math::vec2 local_) const {
	// NativeWindow::offset() is the client-area origin on screen (SDL_GetWindowPosition); no native window means origin zero.
	const auto window = _window.lock();
	const auto native = window != nullptr ? window->nativeWindow() : nullptr;
	if (native == nullptr) {
		return local_;
	}

	const auto origin = native->offset();
	return local_ + math::vec2 { static_cast<float>(origin.x), static_cast<float>(origin.y) };
}
