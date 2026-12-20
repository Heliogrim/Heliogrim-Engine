#include "HeaderBar.hpp"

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
	// shortcut: header metrics are constants until layouts resolve theme box rules, move them there with the sizes.
	constexpr auto headerPadding = Padding { 12.F, 0.F, 12.F, 0.F };
	constexpr float headerGap = 14.F;
	constexpr float menuGap = 2.F;
	constexpr auto menuLabelPadding = Padding { 8.F, 3.F, 8.F, 3.F };
	constexpr auto ctrlkPadding = Padding { 8.F, 0.F, 8.F, 0.F };
	constexpr float ctrlkGap = 6.F;
	constexpr auto kbdPadding = Padding { 5.F, 1.F, 5.F, 1.F };

	[[nodiscard]] sptr<Text> makeMenuText(string label_);

	[[nodiscard]] sptr<Widget> makeGrowSpacer();

	[[nodiscard]] sptr<Widget> makeCtrlkField();

}

/**/

HeaderBar::HeaderBar(
	ref<EventRouter> router_,
	wptr<Window> window_,
	ref<EditorShell> shell_,
	ref<PanelRegistry> registry_
) :
	_router(router_),
	_window(::hg::move(window_)),
	_shell(shell_),
	_registry(registry_) {}

HeaderBar::~HeaderBar() = default;

void HeaderBar::closePopups() {
	// The panel list is a sub popup of the menu item, closing the menu takes it along.
	if (_menu.has_value()) {
		const auto handle = *_menu;
		_menu = None;
		_router.closePopup(handle);
	}
}

void HeaderBar::build() {
	setName("header-bar");
	// The Stack places every child by its own placement, like the footer.
	getLayoutAttributes().update<attr::BoxLayout::placement>(ReflowPlacement::eTopLeft);
	getLayoutAttributes().update<attr::BoxLayout::widthGrow>(1.F);

	auto background = make_sptr<Surface>();
	background->component = EditorUiComponentNames::headerBar;
	addChild(::hg::move(background));

	auto row = make_sptr<HorizontalLayout>();
	row->set<attr::BoxLayout::padding>(headerPadding);
	row->set<attr::FlexLayout::colGap>(headerGap);
	row->set<attr::BoxLayout::widthGrow>(1.F);
	row->set<attr::BoxLayout::heightGrow>(1.F);
	row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);
	addChild(row);

	auto menus = make_sptr<HorizontalLayout>();
	menus->set<attr::FlexLayout::colGap>(menuGap);
	menus->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);

	const auto weak = wptr<HeaderBar> { std::static_pointer_cast<HeaderBar>(shared_from_this()) };

	for (const auto* label : { "File", "Edit", "View", "Build", "Window", "Help" }) {
		if (label != "View"sv) {
			menus->addChild(makeMenuText(label));
			continue;
		}

		auto view = make_sptr<ActionButton>();
		view->setName("header-view");
		view->addChild(makeStateSurface(UikitComponentNames::ghostButton));
		view->addChild(makeMenuText(label));
		view->onClick = [weak]() {
			if (const auto locked = weak.lock()) { locked->openMenu(); }
		};
		_menuButton = view;
		menus->addChild(::hg::move(view));
	}

	row->addChild(::hg::move(menus));
	row->addChild(makeGrowSpacer());
	row->addChild(makeCtrlkField());
	row->addChild(makeGrowSpacer());
}

void HeaderBar::openMenu() {
	const auto window = _window.lock();
	if (_menu.has_value() || window == nullptr) { return; }

	const auto weak = wptr<HeaderBar> { std::static_pointer_cast<HeaderBar>(shared_from_this()) };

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

			locked->_shell.resetLayout(locked->_menuButton);

			return true;
		}
	);

	// Open below the whole bar, not the label: the label can be shorter than the band.
	auto anchor = anchorOf(*_menuButton, PopupSide::eBelow, PopupAlign::eStart);
	const auto& band = getLayoutState();
	anchor.size.y = band.layoutOffset.y + band.layoutSize.y - anchor.offset.y;

	_menu = _router.openPopup(
		window,
		builder.construct(),
		anchor,
		wptr<Widget> { _menuButton },
		None,
		[weak]() {
			if (const auto locked = weak.lock()) { locked->_menu = None; }
		}
	);
}

sptr<HeaderBar> HeaderBar::make(
	ref<EventRouter> router_,
	wptr<Window> window_,
	ref<EditorShell> shell_,
	ref<PanelRegistry> registry_
) {
	auto self = make_sptr<HeaderBar>(router_, ::hg::move(window_), shell_, registry_);
	self->build();

	return self;
}

/**/

namespace {
	sptr<Text> makeMenuText(string label_) {
		auto label = make_sptr<Text>(ReflowClassList { EditorUiComponentNames::headerMenuText }, nullptr);
		label->setText(label_);
		label->set<attr::BoxLayout::padding>(menuLabelPadding);

		return label;
	}

	sptr<Widget> makeGrowSpacer() {
		auto spacer = make_sptr<HorizontalLayout>();
		spacer->set<attr::BoxLayout::widthGrow>(1.F);

		return spacer;
	}

	sptr<Widget> makeCtrlkField() {
		auto row = make_sptr<HorizontalLayout>();
		row->set<attr::BoxLayout::padding>(ctrlkPadding);
		row->set<attr::FlexLayout::colGap>(ctrlkGap);
		row->set<attr::BoxLayout::widthGrow>(1.F);
		row->set<attr::BoxLayout::heightGrow>(1.F);
		row->set<attr::FlexLayout::align>(ReflowAlignment::eCenter);

		auto hint = make_sptr<Text>(ReflowClassList { EditorUiComponentNames::ctrlkText }, nullptr);
		hint->setText("Search anywhere");
		row->addChild(::hg::move(hint));
		row->addChild(makeGrowSpacer());

		auto chipText = make_sptr<Text>(ReflowClassList { EditorUiComponentNames::kbdText }, nullptr);
		chipText->setText("Ctrl K");
		chipText->set<attr::BoxLayout::padding>(kbdPadding);

		auto chipSurface = make_sptr<Surface>();
		chipSurface->component = EditorUiComponentNames::kbd;

		auto chip = make_sptr<uikit::Stack>();
		chip->addChild(::hg::move(chipSurface));
		chip->addChild(::hg::move(chipText));
		row->addChild(::hg::move(chip));

		auto background = make_sptr<Surface>();
		background->component = EditorUiComponentNames::ctrlkField;

		auto field = make_sptr<uikit::Stack>();
		field->addChild(::hg::move(background));
		field->addChild(::hg::move(row));

		return field;
	}
}
