#include "StatusFooter.hpp"

#include "EditorShell.hpp"

import Editor.UI;
import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow::uikit;
using namespace hg::engine::reflow;
using namespace hg;

/**/

namespace {
	// shortcut: footer metrics are constants until the theme provides shell sizes, move them there with the colours.
	constexpr auto footerPadding = Padding { 14.F, 0.F, 14.F, 0.F };
	constexpr float footerGap = 16.F;

	[[nodiscard]] sptr<ActionButton> makeLabelButton(string name_, string label_);

	[[nodiscard]] PopupAnchor anchorOf(ref<const Widget> widget_, const PopupSide side_, const PopupAlign align_);
}

/**/

StatusFooter::StatusFooter(
	ref<EventRouter> router_,
	wptr<Window> window_,
	ref<NotificationCenter> center_,
	ref<EditorShell> shell_,
	ref<PanelRegistry> registry_
) :
	_router(router_),
	_window(::hg::move(window_)),
	_center(&center_),
	_alive(center_.aliveToken()),
	_shell(shell_),
	_registry(registry_) {}

StatusFooter::~StatusFooter() {
	if (_subscription != 0uLL && not _alive.expired()) {
		_center->unsubscribe(_subscription);
	}
}

void StatusFooter::closePopups() {
	// The panel list is a sub popup of the menu item, closing the menu takes it along.
	for (auto* slot : { &_menu, &_history }) {
		if (slot->has_value()) {
			const auto handle = **slot;
			*slot = None;
			_router.closePopup(handle);
		}
	}
}

void StatusFooter::refresh() {
	if (_alive.expired() || _unread == nullptr) { return; }

	const auto unread = _center->unread();
	const auto label = unread > 0u ? std::to_string(unread) + " unread" : string { "Notifications" };
	if (_unread->getText() != label) { _unread->setText(label); }

	auto text = string {};
	const auto running = _center->running();
	if (not running.empty()) {
		// Collapsed to the newest running notice.
		const auto& history = _center->history();
		if (const auto notice = std::ranges::find(history, running.back(), &Notice::id); notice != history.end()) {
			text = string { notice->title };
			if (notice->progress != nullptr) {
				text += " " + std::to_string(static_cast<int>(notice->progress->value.load() * 100.F + 0.5F)) + "%";
			}
		}
	}
	// shortcut: the percentage only moves with centre changes, a ticking refresh arrives with the progress bar.
	if (_progress->getText() != text) { _progress->setText(text); }
}

void StatusFooter::build() {
	setName("status-footer");
	// The Stack places every child by its own placement: top, so the divider sits on the top edge (like the island header).
	getLayoutAttributes().update<attr::BoxLayout::placement>(ReflowPlacement::eTopLeft);
	getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);

	auto background = make_sptr<Surface>();
	background->component = EditorUiComponentNames::statusFooter;
	addChild(::hg::move(background));

	auto divider = make_sptr<Surface>();
	divider->component = EditorUiComponentNames::statusFooterDivider;
	addChild(::hg::move(divider));

	auto row = make_sptr<HorizontalLayout>();
	row->set<attr::BoxLayout::padding>(footerPadding);
	row->set<attr::FlexLayout::colGap>(footerGap);
	row->set<attr::BoxLayout::widthGrow>(1.F);
	row->set<attr::BoxLayout::heightGrow>(1.F);
	// Cross-axis centring: the full-height row pins children to the top otherwise.
	row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	addChild(row);

	const auto self = std::dynamic_pointer_cast<StatusFooter>(shared_from_this());
	::hg::assertd(self != nullptr);
	const auto weak = wptr<StatusFooter> { self };

	auto menu = makeLabelButton("footer-menu", "View");
	menu->onClick = [weak]() {
		if (const auto locked = weak.lock()) { locked->openMenu(); }
	};
	_menuButton = menu;
	row->addChild(::hg::move(menu));

	auto spacer = make_sptr<HorizontalLayout>();
	spacer->set<attr::BoxLayout::widthGrow>(1.F);
	row->addChild(::hg::move(spacer));

	_progress = make_sptr<Text>(ReflowClassList { EditorUiComponentNames::statusFooterText }, nullptr);
	_progress->setName("footer-progress");
	row->addChild(_progress);

	auto history = makeLabelButton("footer-history", "Notifications");
	history->onClick = [weak]() {
		if (const auto locked = weak.lock()) { locked->openHistory(); }
	};
	_unread = std::dynamic_pointer_cast<Text>(history->children()->front());
	::hg::assertd(_unread != nullptr);
	_unread->setName("footer-unread");
	row->addChild(::hg::move(history));
}

void StatusFooter::openHistory() {
	const auto window = _window.lock();
	if (_alive.expired() || _history.has_value() || window == nullptr) { return; }

	_history = _router.openPopup(
		window,
		makeNotificationHistory(_router, *_center),
		anchorOf(*this, PopupSide::eAbove, PopupAlign::eEnd),
		wptr<Widget> { shared_from_this() },
		None,
		[weak = wptr<StatusFooter> { std::static_pointer_cast<StatusFooter>(shared_from_this()) }]() {
			if (const auto locked = weak.lock()) {
				locked->_history = None;
				locked->refresh();
			}
		}
	);
	refresh();
}

void StatusFooter::openMenu() {
	const auto window = _window.lock();
	if (_menu.has_value() || window == nullptr) { return; }

	const auto weak = wptr<StatusFooter> { std::static_pointer_cast<StatusFooter>(shared_from_this()) };

	auto builder = MenuBuilder {};
	auto panels = builder.addItem("panels");
	panels.setTitle("Panels >"sv).setPrecedence(1100u);
	for (const auto& kind : _registry.toolPanels()) {
		auto entry = panels.addSubItem("panel-" + string { kind->id });
		entry.setTitle(kind->title).setAction(
			[weak, id = String { kind->id }]() {
				if (const auto locked = weak.lock()) { locked->_shell.showToolPanel(id); }

				return true;
			}
		);
	}

	auto reset = builder.addItem("reset");
	reset.setTitle("Reset layout..."sv).setPrecedence(1200u).setAction(
		[weak]() {
			const auto locked = weak.lock();
			if (locked == nullptr) { return true; }

			// Focus lands on the menu button first: the dialog restores it on close.
			if (const auto win = locked->_window.lock()) { locked->_router.focus(win, locked->_menuButton); }
			locked->_shell.resetLayout();

			return true;
		}
	);

	_menu = _router.openPopup(
		window,
		builder.construct(),
		anchorOf(*_menuButton, PopupSide::eAbove, PopupAlign::eStart),
		wptr<Widget> { _menuButton },
		None,
		[weak]() {
			if (const auto locked = weak.lock()) { locked->_menu = None; }
		}
	);
}

sptr<StatusFooter> StatusFooter::make(
	ref<EventRouter> router_,
	wptr<Window> window_,
	ref<NotificationCenter> center_,
	ref<EditorShell> shell_,
	ref<PanelRegistry> registry_
) {
	auto self = make_sptr<StatusFooter>(router_, ::hg::move(window_), center_, shell_, registry_);
	self->build();

	self->_subscription = center_.subscribe([weak = wptr<StatusFooter> { self }]() {
		if (const auto locked = weak.lock()) { locked->refresh(); }
	});
	self->refresh();

	return self;
}

/**/

namespace {
	sptr<ActionButton> makeLabelButton(string name_, string label_) {
		auto button = make_sptr<ActionButton>();
		button->setName(name_);
		auto label = make_sptr<Text>(ReflowClassList { EditorUiComponentNames::statusFooterText }, nullptr);
		label->setText(label_);
		button->addChild(::hg::move(label));

		return button;
	}

	PopupAnchor anchorOf(ref<const Widget> widget_, const PopupSide side_, const PopupAlign align_) {
		const auto& layout = widget_.getLayoutState();

		return PopupAnchor { .offset = layout.layoutOffset, .size = layout.layoutSize, .side = side_, .align = align_ };
	}
}
