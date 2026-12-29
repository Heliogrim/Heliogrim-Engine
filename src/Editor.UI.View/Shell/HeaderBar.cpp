#include "HeaderBar.hpp"

#include "EditorShell.hpp"
#include "WindowGlyph.hpp"

import Editor.UI;
import Engine.Common;
import Engine.Platform;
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
	constexpr auto headerPadding = Padding { 12.F, 0.F, 3.F * 46.F + 12.F, 0.F };
	constexpr float headerGap = 14.F;
	constexpr float menuGap = 2.F;
	constexpr auto menuLabelPadding = Padding { 8.F, 3.F, 8.F, 3.F };
	constexpr auto ctrlkPadding = Padding { 8.F, 0.F, 8.F, 0.F };
	constexpr float ctrlkGap = 6.F;
	/** Position in which makeWindowButton adds the glyph. */
	constexpr u32 glyphChild = 1u;

	[[nodiscard]] sptr<Text> makeMenuText(string label_);

	[[nodiscard]] sptr<Widget> makeGrowSpacer();

	[[nodiscard]] sptr<Widget> makeCtrlkField();

	/** The layout rectangle of widget_, rounded outwards to whole pixels. */
	[[nodiscard]] math::Extent2i32 pixelsOf(ref<const Widget> widget_);

	/** Sends the command_ to the native window of window_ at click time, if both still exist. */
	[[nodiscard]] sptr<ActionButton> makeWindowButton(
		const StringView name_,
		const StringView component_,
		const WindowGlyphKind glyph_,
		wptr<Window> window_,
		void (*command_)(ref<engine::platform::NativeWindow>)
	);

	class ShrinkableStack final :
		public InheritMeta<ShrinkableStack, uikit::Stack> {
	public:
		PrefetchSizing prefetchSizing(ReflowAxis axis_, ref<const ReflowState> state_) const override;
	};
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

void HeaderBar::syncWindow() {
	const auto window = _window.lock();
	if (window == nullptr) { return; }

	const auto native = window->nativeWindow();
	if (native == nullptr) { return; }

	if (const auto maximized = native->maximized(); maximized != _maximizedShown) {
		_maximizedShown = maximized;
		_maximizeButton->setChild(
			glyphChild,
			make_sptr<WindowGlyph>(maximized ? WindowGlyphKind::eRestore : WindowGlyphKind::eMaximize)
		);
	}

	// An empty band while a popup is open, so that the first press closes it.
	auto areas = _router.hasOpenPopup(window.get()) ? engine::platform::WindowDragAreas {} : dragAreas();
	if (areas != _published) {
		_published = areas;
		native->setDragAreas(::hg::move(areas));
	}
}

void HeaderBar::build() {
	setName("header-bar");
	// The Stack places every child by its own placement; only the window buttons are narrower than the header.
	getLayoutAttributes().update<attr::BoxLayout::placement>(ReflowPlacement::eTopRight);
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

	_menus = menus;
	_field = makeCtrlkField();

	row->addChild(::hg::move(menus));
	row->addChild(makeGrowSpacer());
	row->addChild(_field);
	row->addChild(makeGrowSpacer());

	// Outside the row, so nothing in the row can squeeze the window buttons.
	auto buttons = make_sptr<HorizontalLayout>();
	buttons->set<attr::FlexLayout::colGap>(0.F);
	buttons->addChild(
		makeWindowButton(
			"header-minimize",
			EditorUiComponentNames::windowButton,
			WindowGlyphKind::eMinimize,
			_window,
			[](ref<engine::platform::NativeWindow> native_) { native_.minimize(); }
		)
	);
	_maximizeButton = makeWindowButton(
		"header-maximize",
		EditorUiComponentNames::windowButton,
		WindowGlyphKind::eMaximize,
		_window,
		[](ref<engine::platform::NativeWindow> native_) { native_.setMaximized(not native_.maximized()); }
	);
	buttons->addChild(_maximizeButton);
	buttons->addChild(
		makeWindowButton(
			"header-close",
			EditorUiComponentNames::windowCloseButton,
			WindowGlyphKind::eClose,
			_window,
			[](ref<engine::platform::NativeWindow> native_) { native_.requestClose(); }
		)
	);
	_buttons = buttons;
	addChild(::hg::move(buttons));
}

void HeaderBar::openMenu() {
	const auto window = _window.lock();
	if (_menu.has_value() || window == nullptr) { return; }

	const auto weak = wptr<HeaderBar> { std::static_pointer_cast<HeaderBar>(shared_from_this()) };

	auto builder = MenuBuilder {};
	auto panels = builder.addItem("panels");
	panels.setTitle("Panels"sv).setPrecedence(1100u);
	for (const auto& kind : _registry.toolPanels()) {
		auto entry = panels.addSubItem("panel-" + string { kind->id });
		entry.setTitle(kind->title).setIcon(kind->icon).setAction(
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

engine::platform::WindowDragAreas HeaderBar::dragAreas() const {
	auto areas = engine::platform::WindowDragAreas { .band = pixelsOf(*this), .holes = {} };

	for (const auto& menu : *_menus->children()) { areas.holes.push_back(pixelsOf(*menu)); }
	areas.holes.push_back(pixelsOf(*_field));
	for (const auto& button : *_buttons->children()) { areas.holes.push_back(pixelsOf(*button)); }

	return areas;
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

		auto chip = uikit::makeKbd("Ctrl K");
		row->addChild(::hg::move(chip));

		auto background = make_sptr<Surface>();
		background->component = EditorUiComponentNames::ctrlkField;

		auto field = make_sptr<ShrinkableStack>();
		field->addChild(::hg::move(background));
		field->addChild(::hg::move(row));

		return field;
	}

	math::Extent2i32 pixelsOf(ref<const Widget> widget_) {
		const auto& layout = widget_.getLayoutState();
		const auto x = static_cast<s32>(std::floor(layout.layoutOffset.x));
		const auto y = static_cast<s32>(std::floor(layout.layoutOffset.y));
		const auto right = static_cast<s32>(std::ceil(layout.layoutOffset.x + layout.layoutSize.x));
		const auto bottom = static_cast<s32>(std::ceil(layout.layoutOffset.y + layout.layoutSize.y));

		return math::Extent2i32 { right - x, bottom - y, x, y };
	}

	sptr<ActionButton> makeWindowButton(
		const StringView name_,
		const StringView component_,
		const WindowGlyphKind glyph_,
		wptr<Window> window_,
		void (*command_)(ref<engine::platform::NativeWindow>)
	) {
		auto button = make_sptr<ActionButton>();
		button->setName(name_);
		button->takesFocus = false;
		button->getLayoutAttributes().update<attr::BoxLayout::placement>(ReflowPlacement::eMiddleCenter);
		button->addChild(makeStateSurface(component_));
		button->addChild(make_sptr<WindowGlyph>(glyph_));
		button->onClick = [window = ::hg::move(window_), command_]() {
			const auto locked = window.lock();
			if (locked == nullptr) { return; }

			if (auto native = locked->nativeWindow(); native != nullptr) { command_(*native); }
		};

		return button;
	}

	PrefetchSizing ShrinkableStack::prefetchSizing(ReflowAxis axis_, ref<const ReflowState> state_) const {
		auto result = uikit::Stack::prefetchSizing(axis_, state_);
		// The theme's fixed width is the preferred width too; only the minimum may give way in a narrow header.
		result.minSizing.x = 0.F;

		return result;
	}
}
