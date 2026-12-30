#include "TabStack.hpp"

#include <Engine.Reflow.Uikit/UikitComponentNames.hpp>
#include <Engine.Reflow.Uikit/Atom/Text.hpp>
#include <Engine.Reflow.Uikit/Atom/Layout/HorizontalLayout.hpp>
#include <Engine.Reflow.Uikit/Desc/Surface.hpp>
#include <Engine.Reflow.Uikit/Exp/ActionButton.hpp>

import Engine.Input;
import Engine.Reflow;
import std;

using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

namespace {
	[[nodiscard]] sptr<Widget> makeHeaderSpacer(const StringView component_);

	/**
	 * Tab header; presses start a pointer capture and, past the threshold, a tab drag.
	 */
	class TabHeader final :
		public Button {
	public:
		std::function<void()> onPress;
		std::function<void(math::vec2)> onDragStart;

		bool pressed = false;
		bool dragging = false;
		math::vec2 origin { 0.F };

		sptr<Text> title;
		sptr<Widget> icon;
		sptr<ActionButton> slot;
		sptr<Surface> dirtyDot;
		sptr<Text> closeGlyph;
		bool dirty = false;

	public:
		void setDirty(const bool dirty_) {
			dirty = dirty_;
			updateSlot();
		}

		void onStyleStatesChanged() override {
			Button::onStyleStatesChanged();

			if (title != nullptr) {
				title->onStyleStatesChanged();
			}

			if (icon != nullptr) {
				icon->onStyleStatesChanged();
			}

			updateSlot();
		}

		// The router reaches the pill through a weak hover path, so a tab removed mid-hover just stops receiving state changes.
		/** Attaches the close glyph while hovered or selected, else the dirty dot, else nothing; the slot box never changes. */
		void updateSlot() {
			if (slot == nullptr) {
				return;
			}

			const auto states = styleStates();
			const auto next = (states & InteractiveStateFlagBits::eHover) || (states & InteractiveStateFlagBits::eSelected) ?
				SlotContent::eClose :
				(dirty ? SlotContent::eDirty : SlotContent::eNone);

			if (_shown == next) {
				return;
			}

			_shown = next;
			auto surface = slot->children()->empty() ? nullptr : slot->children()->front();
			slot->clearChildren();
			if (surface != nullptr) {
				slot->addChild(::hg::move(surface));
			}

			if (next == SlotContent::eClose) {
				slot->addChild(closeGlyph);

			} else if (next == SlotContent::eDirty) {
				slot->addChild(dirtyDot);
			}
		}

		EventReply invokeOnMouseButtonDown(ref<const MouseEvent> event_) override {
			if (event_._button != ::hg::engine::input::mouse::left) {
				return EventReply::unhandled();
			}

			Button::invokeOnMouseButtonDown(event_);
			pressed = true;
			dragging = false;
			origin = math::vec2 { static_cast<float>(event_._pointer.x), static_cast<float>(event_._pointer.y) };
			onPress();
			return EventReply::handled().withCapture();
		}

		EventReply invokeOnMouseMove(ref<const MouseMoveEvent> event_) override {
			if (not pressed) {
				return Button::invokeOnMouseMove(event_);
			}

			// Once dragging, the move bubbles on to the dock area.
			if (dragging) {
				return EventReply::unhandled();
			}

			const auto delta = event_._pointer - origin;
			if (std::sqrt(delta.x * delta.x + delta.y * delta.y) < TabStack::dragThreshold) {
				return EventReply::consumed();
			}

			dragging = true;
			onDragStart(event_._pointer);
			return EventReply::unhandled();
		}

		EventReply invokeOnMouseButtonUp(ref<const MouseEvent> event_) override {
			Button::invokeOnMouseButtonUp(event_);
			const auto wasDragging = std::exchange(dragging, false);
			if (not std::exchange(pressed, false)) {
				return EventReply::unhandled();
			}

			return wasDragging ? EventReply::unhandled() : EventReply::handled();
		}

	private:
		enum class SlotContent : u8 {
			eNone,
			eDirty,
			eClose
		};

		Opt<SlotContent> _shown;
	};

	// shortcut: the content is inset by hand because there is no rounded clip, drop the padding once the island clips its content.
	constexpr auto contentPadding = Padding { 4.F, 0.F, 4.F, 4.F };
}

TabStack::TabStack(ref<EventRouter> router_) :
	InheritMeta(),
	_router(router_),
	_column(make_sptr<VerticalLayout>()),
	_header(make_sptr<Stack>()),
	_collapse(make_sptr<ActionButton>()),
	_headers(make_sptr<HorizontalLayout>()),
	_content(make_sptr<Stack>()) {

	// The column lays the header band and the content below one another.
	_column->set<attr::BoxLayout::widthGrow>(1.F);
	_column->set<attr::BoxLayout::heightGrow>(1.F);
	_column->set<attr::FlexLayout::rowGap>(0.F);

	// The band takes its height from the "tab-stack" box rule; the divider sits on its bottom edge through the bottom placement.
	_header->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
	_header->getLayoutAttributes().update<attr::BoxLayout::heightGrow>(0.F);
	_header->getLayoutAttributes().update<attr::BoxLayout::placement>(ReflowPlacement::eBottomLeft);

	auto background = make_sptr<Surface>();
	background->component = String { UikitComponentNames::tabStack };
	_header->addChild(::hg::move(background));

	auto divider = make_sptr<Surface>();
	divider->component = String { UikitComponentNames::islandDivider };
	_header->addChild(::hg::move(divider));

	// The row holds the pills, a growing spacer and the collapse button. Theme-owned spacers make every distance.
	auto row = make_sptr<HorizontalLayout>();
	row->set<attr::BoxLayout::widthGrow>(1.F);
	row->set<attr::BoxLayout::heightGrow>(1.F);
	row->set<attr::FlexLayout::colGap>(0.F);
	row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	row->addChild(makeHeaderSpacer(UikitComponentNames::tabBandPadStart));
	_headers->set<attr::FlexLayout::colGap>(0.F);
	_headers->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	row->addChild(_headers);

	auto spacer = make_sptr<Stack>();
	spacer->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
	row->addChild(makeHeaderSpacer(UikitComponentNames::tabGap));
	row->addChild(::hg::move(spacer));
	row->addChild(makeHeaderSpacer(UikitComponentNames::tabGap));

	auto collapseGlyph = make_sptr<Text>();
	collapseGlyph->setText("-");
	_collapse->addChild(makeStateSurface(UikitComponentNames::islandAction));
	_collapse->addChild(::hg::move(collapseGlyph));
	row->addChild(_collapse);
	row->addChild(makeHeaderSpacer(UikitComponentNames::tabBandPadEnd));
	_header->addChild(::hg::move(row));

	_column->addChild(_header);

	// The content area takes all space below the band; without it, panel content shrinks to its desired size (zero for the viewport).
	_content->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);
	_content->getLayoutAttributes().update<attr::BoxLayout::heightGrow>(1.F);

	_content->getLayoutAttributes().update<attr::BoxLayout::padding>(contentPadding);
	_column->addChild(_content);
}

TabStack::~TabStack() = default;

void TabStack::addTab(ref<const PanelId> id_, const StringView title_, sptr<Widget> content_, const Opt<u32> at_) {

	const auto self = wptr<TabStack> { std::static_pointer_cast<TabStack>(shared_from_this()) };

	// Lazy: children can only be attached once shared_from_this is valid.
	if (children()->empty()) {
		// The island frame covers the whole stack.
		auto island = make_sptr<Surface>();
		island->component = String { UikitComponentNames::island };
		Stack::addChild(::hg::move(island));
		Stack::addChild(_column);

		_collapse->onClick = [self] {
			const auto stack = self.lock();
			if (stack == nullptr || not stack->_active.has_value() || not stack->onCollapseRequested) {
				return;
			}

			stack->onCollapseRequested(*stack->_active);
		};
	}

	auto scope = make_sptr<FocusScope>(FocusScopeKind::ePanel);
	scope->setContent(content_);

	auto header = make_sptr<TabHeader>();
	header->addChild(makeStateSurface(UikitComponentNames::tab));

	// Weak: a router-captured header may outlive the stack.
	header->onPress = [self, id = id_] {
		if (const auto stack = self.lock()) {
			stack->activate(id, false);
		}
	};
	header->onDragStart = [self, id = id_](const math::vec2 pointer_) {
		if (const auto stack = self.lock(); stack != nullptr && stack->onTabDragStart) {
			stack->onTabDragStart(id, pointer_);
		}
	};

	auto row = make_sptr<HorizontalLayout>();
	row->set<attr::FlexLayout::colGap>(0.F);
	row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	row->addChild(makeHeaderSpacer(UikitComponentNames::tabPadX));

	if (makeIcon) {
		header->icon = makeIcon(id_, *header);
		if (header->icon != nullptr) {
			row->addChild(header->icon);
			row->addChild(makeHeaderSpacer(UikitComponentNames::tabContentGap));
		}
	}

	header->title = make_sptr<Text>(ReflowClassList { UikitComponentNames::tabTitle }, nullptr);
	header->title->stateHost = header;
	header->title->setText(string { title_ });
	// The pill sizes to its title; a shrinking title would wrap onto a second line and overflow the header.
	header->title->getLayoutAttributes().update<attr::BoxLayout::widthShrink>(0.F);
	row->addChild(header->title);

	auto close = make_sptr<ActionButton>();
	close->addChild(makeStateSurface(UikitComponentNames::tabSlot));
	close->onClick = [self, id = id_] {
		if (const auto stack = self.lock(); stack != nullptr && stack->onCloseRequested) {
			stack->onCloseRequested(id);
		}
	};

	header->dirtyDot = make_sptr<Surface>();
	header->dirtyDot->component = String { UikitComponentNames::tabDirty };
	header->dirtyDot->getLayoutAttributes().update<attr::BoxLayout::placement>(ReflowPlacement::eMiddleCenter);

	header->closeGlyph = make_sptr<Text>(ReflowClassList { UikitComponentNames::tabClose }, nullptr);
	header->closeGlyph->setText("x");
	header->closeGlyph->getLayoutAttributes().update<attr::BoxLayout::placement>(ReflowPlacement::eMiddleCenter);

	header->slot = close;
	row->addChild(makeHeaderSpacer(UikitComponentNames::tabContentGap));
	row->addChild(close);
	row->addChild(makeHeaderSpacer(UikitComponentNames::tabPadX));

	auto pill = make_sptr<VerticalLayout>();
	pill->set<attr::FlexLayout::rowGap>(0.F);
	pill->addChild(makeHeaderSpacer(UikitComponentNames::tabPadY));
	pill->addChild(::hg::move(row));
	pill->addChild(makeHeaderSpacer(UikitComponentNames::tabPadY));
	header->addChild(::hg::move(pill));
	header->updateSlot();

	const auto index = std::min<size_t>(at_.value_or(static_cast<u32>(_tabs.size())), _tabs.size());
	_tabs.insert(_tabs.begin() + static_cast<std::ptrdiff_t>(index), Tab { id_, ::hg::move(scope), header, close });
	rebuildHeaders();

	if (not _active.has_value()) {
		activate(id_);
	}
}

void TabStack::removeTab(ref<const PanelId> id_) {

	const auto it = std::ranges::find(_tabs, id_, &Tab::id);
	if (it == _tabs.end()) {
		return;
	}

	const auto index = static_cast<size_t>(it - _tabs.begin());
	const auto wasActive = _active.has_value() && *_active == id_;
	_tabs.erase(it);
	rebuildHeaders();

	if (not wasActive) {
		return;
	}

	_content->clearChildren();
	_active.reset();
	if (not _tabs.empty()) {
		activate(_tabs[std::min(index, _tabs.size() - 1uz)].id);
	}
}

void TabStack::activate(ref<const PanelId> id_, const bool restoreFocus_) {

	const auto it = std::ranges::find(_tabs, id_, &Tab::id);
	if (it == _tabs.end()) {
		return;
	}

	const auto changed = not _active.has_value() || not(*_active == id_);
	if (changed) {
		_active = id_;
		_content->clearChildren();
		_content->addChild(it->scope);
		for (const auto& tab : _tabs) {
			tab.header->setStyleState(InteractiveStateFlagBits::eSelected, tab.id == id_);
		}
	}

	if (const auto window = Cast<Window>(root()); window != nullptr) {
		auto target = restoreFocus_ ? it->scope->remembered() : nullptr;
		if (target == nullptr) {
			target = it->scope;
		}
		_router.focus(window, target);
	}

	if (changed && onActivated) {
		onActivated(id_);
	}
}

Opt<PanelId> TabStack::activeTab() const {
	return _active;
}

sptr<FocusScope> TabStack::scopeOf(ref<const PanelId> id_) const {
	const auto it = std::ranges::find(_tabs, id_, &Tab::id);
	return it != _tabs.end() ? it->scope : nullptr;
}

sptr<Widget> TabStack::headerOf(ref<const PanelId> id_) const {
	const auto it = std::ranges::find(_tabs, id_, &Tab::id);
	return it != _tabs.end() ? it->header : nullptr;
}

void TabStack::setDirty(ref<const PanelId> id_, const bool dirty_) {
	const auto it = std::ranges::find(_tabs, id_, &Tab::id);
	if (it != _tabs.end()) {
		static_cast<TabHeader&>(*it->header).setDirty(dirty_);
	}
}

bool TabStack::isDirty(ref<const PanelId> id_) const {
	const auto it = std::ranges::find(_tabs, id_, &Tab::id);
	return it != _tabs.end() && static_cast<const TabHeader&>(*it->header).dirty;
}

sptr<Widget> TabStack::closeButtonOf(ref<const PanelId> id_) const {
	const auto it = std::ranges::find(_tabs, id_, &Tab::id);
	return it != _tabs.end() ? it->close : nullptr;
}

sptr<Widget> TabStack::collapseButtonOf(ref<const PanelId> id_) const {
	return _active.has_value() && *_active == id_ ? _collapse : nullptr;
}

EventReply TabStack::invokeOnKeyDown(ref<const KeyboardEvent> event_) {

	if (event_._key == input::key::tab && (event_._modifier & input::mod::ctrl) != 0u) {
		shift((event_._modifier & input::mod::shift) != 0u);
		return EventReply::consumed();
	}

	return Stack::invokeOnKeyDown(event_);
}

void TabStack::rebuildHeaders() {
	_headers->clearChildren();
	for (const auto& tab : _tabs) {
		if (not _headers->children()->empty()) {
			_headers->addChild(makeHeaderSpacer(UikitComponentNames::tabGap));
		}
		_headers->addChild(tab.header);
	}
}

void TabStack::shift(const bool backwards_) {

	if (_tabs.size() < 2uz || not _active.has_value()) {
		return;
	}

	const auto it = std::ranges::find(_tabs, *_active, &Tab::id);
	const auto index = static_cast<size_t>(it - _tabs.begin());
	const auto next = backwards_ ? (index + _tabs.size() - 1uz) % _tabs.size() : (index + 1uz) % _tabs.size();
	activate(_tabs[next].id);
}

/**/

namespace {
	// Takes only the size its style pins, so an unthemed header has no padding.
	[[nodiscard]] sptr<Widget> makeHeaderSpacer(const StringView component_) {
		auto spacer = makeSpacer(component_);
		spacer->getLayoutAttributes().update<attr::BoxLayout::widthGrow>(0.F);
		spacer->getLayoutAttributes().update<attr::BoxLayout::heightGrow>(0.F);
		return spacer;
	}
}
