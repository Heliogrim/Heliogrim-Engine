#include "pch.h"

/**/

#include <Editor.UI.Theme/EditorTheme.hpp>
#include <Editor.UI.Theme/EditorTokens.hpp>
#include <Engine.Common/__macro.hpp>
#include <Engine.Reflow.Test/TestWindowManager.hpp>

#include "WidgetLookup.hpp"

import Editor.UI;
import Engine.Common;
import Engine.Input;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::editor::ui;
using namespace hg::engine::reflow;
using namespace hg;

namespace hg::test {
	namespace {
		template <class T_>
		void collect(ref<const sptr<Widget>> from_, ref<Vector<sptr<T_>>> out_);

		[[nodiscard]] sptr<uikit::Text> textIn(ref<const sptr<Widget>> from_, const StringView text_);

		// The highlight surface of a menu row is the first one below it.
		[[nodiscard]] f32 surfaceWidth(ref<const sptr<MenuItem>> row_);
	}

	class ContextMenuV4 :
		public testing::Test {
	public:
		ReflowState state;
		LayoutContext ctx {
			.localOffset = math::vec2 { 0.F },
			.localSize = math::vec2 { 480.F, 320.F },
			.localScale = 1.F
		};
		sptr<Window> window;
		sptr<editor::ui::Menu> menu;
		Vector<sptr<MenuItem>> rows;

		void SetUp() override {
			auto builder = MenuBuilder {};
			auto copy = builder.addItem("Copy"sv);
			copy.setTitle("Copy"sv).setShortcut("Ctrl C"sv).setSpacer(false, true);
			auto remove = builder.addItem("Remove"sv);
			remove.setTitle("Remove"sv).setDestructive(true);
			show(builder.construct());
		}

		void show(sptr<editor::ui::Menu> menu_) {
			menu = ::hg::move(menu_);

			// The window stretches its content, so a non-growing box hosts the menu at its own size, like a popup host.
			auto wrapper = make_sptr<uikit::BoxLayout>();
			wrapper->setChild(menu);

			auto themes = Vector<theming::Theme> {};
			themes.emplace_back(makeEditorTheme({}));
			auto provider = make_sptr<uikit::ThemeProvider>();
			provider->setChild(wrapper);
			provider->setProviderThemes(::hg::move(themes));

			window = make_sptr<Window>();
			window->setClientSize(math::vec2 { 480.F, 320.F });
			window->setContent(provider);
			provider->cascadeContextChange(false);
			ReflowEngine::tick(state, window, clone(ctx));

			rows.clear();
			collect<MenuItem>(static_cast<sptr<Widget>>(menu), rows);
		}

		void TearDown() override {
			rows.clear();
			menu.reset();
			window.reset();
		}

		[[nodiscard]] sptr<Widget> menuWidget() const { return menu; }
	};

	TEST_F(ContextMenuV4, RowsAreTwentySixHigh) {
		ASSERT_EQ(rows.size(), 2uz);
		for (const auto& row : rows) {
			EXPECT_FLOAT_EQ(row->getLayoutState().layoutSize.y, 26.F);
		}
	}

	TEST_F(ContextMenuV4, MenuIsAtLeast220Wide) {
		auto surfaces = Vector<sptr<uikit::Surface>> {};
		collect<uikit::Surface>(menuWidget(), surfaces);
		auto background = sptr<uikit::Surface> {};
		for (const auto& surface : surfaces) {
			if (surface->component == "[Menu] > background") {
				background = surface;
			}
		}

		ASSERT_NE(background, nullptr);
		EXPECT_FLOAT_EQ(background->getLayoutState().layoutSize.x, 220.F);
		EXPECT_FLOAT_EQ(menu->getLayoutState().layoutSize.x, 220.F);
	}

	TEST_F(ContextMenuV4, TitlesAlignPastIconColumn) {
		ASSERT_EQ(rows.size(), 2uz);
		for (const auto title : { "Copy"sv, "Remove"sv }) {
			const auto text = textIn(menuWidget(), title);
			ASSERT_NE(text, nullptr);
			const auto row = title == "Copy"sv ? rows[0] : rows[1];
			EXPECT_FLOAT_EQ(text->getLayoutState().layoutOffset.x - row->getLayoutState().layoutOffset.x, 8.F + 14.F + 9.F);
		}
	}

	TEST_F(ContextMenuV4, IconsAreFourteenAndFollowTheTitleColour) {
		auto builder = MenuBuilder {};
		auto open = builder.addItem("Open"sv);
		open.setTitle("Open"sv).setIcon("menu.open"sv).setPrecedence(100u);
		auto plain = builder.addItem("Plain"sv);
		plain.setTitle("Plain"sv).setPrecedence(200u);
		auto remove = builder.addItem("Delete"sv);
		remove.setTitle("Delete"sv).setIcon("menu.delete"sv).setDestructive(true).setPrecedence(300u);

		show(builder.construct());

		ASSERT_EQ(rows.size(), 3uz);
		const auto check = [&](const size_t row_, const StringView component_, ref<const engine::color> tint_) {
			const auto icon = surfaceOf(rows[row_], component_);
			ASSERT_NE(icon, nullptr);
			const auto& box = icon->getLayoutState();
			EXPECT_FLOAT_EQ(box.layoutSize.x, 14.F);
			EXPECT_FLOAT_EQ(box.layoutSize.y, 14.F);
			EXPECT_FLOAT_EQ(box.layoutOffset.x - rows[row_]->getLayoutState().layoutOffset.x, 8.F);
			EXPECT_EQ(icon->getStyleAttributes().valueOf<attr::PaintStyle::tint>(), tint_);
		};
		check(0uz, EditorUiComponentNames::menuIcon, withAlpha(editorTokens.coal.n11, 0.75F));
		check(2uz, EditorUiComponentNames::menuIconDanger, withAlpha(editorTokens.semantic.dangerText, 0.75F));
		EXPECT_EQ(surfaceOf(rows[1], EditorUiComponentNames::menuIcon), nullptr);

		for (const auto [row, title] : { std::pair { 0uz, "Open"sv }, { 1uz, "Plain"sv }, { 2uz, "Delete"sv } }) {
			const auto text = textIn(static_cast<sptr<Widget>>(rows[row]), title);
			ASSERT_NE(text, nullptr);
			const auto& box = rows[row]->getLayoutState();
			EXPECT_FLOAT_EQ(text->getLayoutState().layoutOffset.x - box.layoutOffset.x, 8.F + 14.F + 9.F);
		}
	}

	TEST_F(ContextMenuV4, RowContentIsCentredInTheRow) {
		auto builder = MenuBuilder {};
		auto open = builder.addItem("Open"sv);
		open.setTitle("Open"sv).setIcon("menu.open"sv).setShortcut("Ctrl O"sv).setPrecedence(100u);
		auto parent = builder.addItem("Parent"sv);
		parent.setTitle("Parent"sv).setIcon("menu.open"sv).setPrecedence(200u);
		auto child = parent.addSubItem("Sub"sv);
		child.setTitle("Sub"sv);
		auto plain = builder.addItem("Plain"sv);
		plain.setTitle("Plain"sv).setPrecedence(300u);

		show(builder.construct());

		ASSERT_EQ(rows.size(), 3uz);
		// Without a font a title has no line, this is its height in the editor: 13 px line and 4 px padding above and below.
		constexpr auto editorTitleHeight = 21.F;
		for (const auto [index, title] : { std::pair { 0uz, "Open"sv }, { 1uz, "Parent"sv }, { 2uz, "Plain"sv } }) {
			const auto text = textIn(static_cast<sptr<Widget>>(rows[index]), title);
			ASSERT_NE(text, nullptr);
			text->set<attr::BoxLayout::minHeight>({ ReflowUnitType::eAbsolute, editorTitleHeight });
		}
		ReflowEngine::tick(state, window, clone(ctx));

		const auto centred = [](ref<const sptr<MenuItem>> row_, ref<const sptr<Widget>> widget_) {
			const auto& row = row_->getLayoutState();
			const auto& box = widget_->getLayoutState();
			EXPECT_NEAR(box.layoutOffset.y + box.layoutSize.y * 0.5F, row.layoutOffset.y + row.layoutSize.y * 0.5F, 0.5F);
		};

		for (const auto [index, title, trailing, hasIcon] : {
			std::tuple { 0uz, "Open"sv, "Ctrl O"sv, true },
			{ 1uz, "Parent"sv, "\u203A"sv, true },
			{ 2uz, "Plain"sv, ""sv, false }
		}) {
			SCOPED_TRACE(index);
			const auto row = rows[index];
			const auto text = textIn(static_cast<sptr<Widget>>(row), title);
			ASSERT_NE(text, nullptr);
			EXPECT_FLOAT_EQ(row->getLayoutState().layoutSize.y, 26.F);
			EXPECT_FLOAT_EQ(text->getLayoutState().layoutSize.y, editorTitleHeight);
			// The slot follows the left padding, empty without an icon (InputSelect's options).
			centred(row, (*text->parent()->children())[1]);
			if (hasIcon) {
				const auto icon = surfaceOf(row, EditorUiComponentNames::menuIcon);
				ASSERT_NE(icon, nullptr);
				centred(row, icon);
			}

			// A text box draws its line in its own middle, so a centred box is a centred line.
			centred(row, text);
			if (not trailing.empty()) {
				const auto key = textIn(static_cast<sptr<Widget>>(row), trailing);
				ASSERT_NE(key, nullptr);
				centred(row, key);
			}
		}
	}

	TEST_F(ContextMenuV4, TheSlotWithoutAnIconKeepsTheIconSize) {
		ASSERT_EQ(rows.size(), 2uz);
		const auto title = textIn(menuWidget(), "Copy"sv);
		ASSERT_NE(title, nullptr);
		// Row padding, slot, gap, title.
		const auto& slot = (*title->parent()->children())[1]->getLayoutState();
		EXPECT_FLOAT_EQ(slot.layoutSize.x, 14.F);
		EXPECT_FLOAT_EQ(slot.layoutSize.y, 14.F);
		EXPECT_FLOAT_EQ(slot.layoutOffset.x - rows[0]->getLayoutState().layoutOffset.x, 8.F);
	}

	TEST_F(ContextMenuV4, ShortcutSitsRightAligned) {
		ASSERT_EQ(rows.size(), 2uz);
		const auto shortcut = textIn(menuWidget(), "Ctrl C"sv);
		ASSERT_NE(shortcut, nullptr);
		const auto& row = rows[0]->getLayoutState();
		const auto& key = shortcut->getLayoutState();
		EXPECT_FLOAT_EQ(key.layoutOffset.x + key.layoutSize.x, row.layoutOffset.x + row.layoutSize.x - 8.F);

		auto removeTexts = Vector<sptr<uikit::Text>> {};
		collect<uikit::Text>(static_cast<sptr<Widget>>(rows[1]), removeTexts);
		EXPECT_EQ(removeTexts.size(), 1uz);
	}

	TEST_F(ContextMenuV4, DestructiveTitleIsDanger) {
		const auto remove = textIn(menuWidget(), "Remove"sv);
		const auto copy = textIn(menuWidget(), "Copy"sv);
		ASSERT_NE(remove, nullptr);
		ASSERT_NE(copy, nullptr);
		EXPECT_EQ(remove->getStyleAttributes().valueOf<attr::TextStyle::color>(), editorTokens.semantic.dangerText);
		EXPECT_EQ(copy->getStyleAttributes().valueOf<attr::TextStyle::color>(), editorTokens.coal.n11);
	}

	TEST_F(ContextMenuV4, SeparatorIsInset) {
		auto spacers = Vector<sptr<MenuSpacer>> {};
		collect<MenuSpacer>(menuWidget(), spacers);
		ASSERT_EQ(spacers.size(), 1uz);
		auto lines = Vector<sptr<uikit::Paint>> {};
		collect<uikit::Paint>(static_cast<sptr<Widget>>(spacers.front()), lines);
		ASSERT_FALSE(lines.empty());
		const auto& line = lines.front()->getLayoutState();
		EXPECT_FLOAT_EQ(line.layoutOffset.x - menu->getLayoutState().layoutOffset.x, 4.F + 6.F);
		EXPECT_FLOAT_EQ(line.layoutSize.y, 1.F);
		const auto& menuState = menu->getLayoutState();
		EXPECT_FLOAT_EQ(
			(menuState.layoutOffset.x + menuState.layoutSize.x) - (line.layoutOffset.x + line.layoutSize.x),
			4.F + 6.F
		);
		const auto& spacer = spacers.front()->getLayoutState();
		EXPECT_FLOAT_EQ(spacer.layoutSize.y, 3.F + 1.F + 3.F);
		EXPECT_FLOAT_EQ(line.layoutOffset.y - spacer.layoutOffset.y, 3.F);
	}

	TEST_F(ContextMenuV4, HeadingSitsBetweenSeparatorAndRow) {
		auto builder = MenuBuilder {};
		auto first = builder.addItem("First"sv);
		first.setTitle("First"sv).setPrecedence(100u);
		auto material = builder.addItem("Material"sv);
		material.setTitle("Material"sv).setPrecedence(200u).setSpacer(true, false).setHeading("New asset 2"sv);

		show(builder.construct());

		const auto heading = textIn(menuWidget(), "NEW ASSET 2"sv);
		auto spacers = Vector<sptr<MenuSpacer>> {};
		collect<MenuSpacer>(menuWidget(), spacers);
		ASSERT_NE(heading, nullptr);
		ASSERT_EQ(spacers.size(), 1uz);
		ASSERT_EQ(rows.size(), 2uz);
		const auto& spacer = spacers.front()->getLayoutState();
		const auto& box = heading->getLayoutState();
		const auto& above = rows[0]->getLayoutState();
		const auto gap = spacer.layoutOffset.y - (above.layoutOffset.y + above.layoutSize.y);
		EXPECT_FLOAT_EQ(box.layoutOffset.y, spacer.layoutOffset.y + spacer.layoutSize.y + gap);
		EXPECT_FLOAT_EQ(rows[1]->getLayoutState().layoutOffset.y, box.layoutOffset.y + box.layoutSize.y + gap);
		EXPECT_EQ(heading->getStyleAttributes().valueOf<attr::TextStyle::color>(), editorTokens.coal.n8);
	}

	TEST_F(ContextMenuV4, HeadingKeepsItsInsets) {
		auto builder = MenuBuilder {};
		auto material = builder.addItem("Material"sv);
		material.setTitle("Material"sv).setHeading("New asset 2"sv);

		show(builder.construct());

		const auto heading = textIn(menuWidget(), "NEW ASSET 2"sv);
		ASSERT_NE(heading, nullptr);
		const auto& padding = heading->getLayoutAttributes().valueOf<attr::BoxLayout::padding>();
		EXPECT_FLOAT_EQ(padding.x, 8.F);
		EXPECT_FLOAT_EQ(padding.y, 4.F);
		EXPECT_FLOAT_EQ(padding.z, 8.F);
		EXPECT_FLOAT_EQ(padding.w, 2.F);
	}

	class Menu :
		public testing::Test {
	protected:
		ReflowState state;
		sptr<Window> window;
		sptr<editor::ui::Menu> menu;
		// Focused before the popup opens, closing it hands the focus back.
		sptr<editor::ui::Menu> opener;
		Vector<sptr<MenuItem>> rows;
		s32 first = 0;
		s32 sub = 0;

		void SetUp() override {
			::hg::test::TestWindowManager::install();

			auto builder = MenuBuilder {};
			auto one = builder.addItem("First"sv);
			one.setTitle("First"sv).setPrecedence(100u).setSpacer(false, true).setAction([this]() {
				++first;
				return true;
			});
			auto parent = builder.addItem("Parent"sv);
			parent.setTitle("Parent"sv).setPrecedence(200u);
			auto child = parent.addSubItem("Sub"sv);
			child.setTitle("Sub"sv).setIcon("menu.open"sv).setAction([this]() {
				++sub;
				return true;
			});
			auto other = parent.addSubItem("Sub2"sv);
			other.setTitle("Sub2"sv).setAction([this]() {
				++sub;
				return true;
			});
			auto last = builder.addItem("Last"sv);
			last.setTitle("Last"sv).setPrecedence(300u).setHeading("Create"sv);
			menu = builder.construct();
			collect<MenuItem>(static_cast<sptr<Widget>>(menu), rows);

			auto themes = Vector<theming::Theme> {};
			themes.emplace_back(makeEditorTheme({}));
			window = make_sptr<Window>();
			window->setClientSize(math::vec2 { 480.F, 320.F });
			window->setProviderThemes(::hg::move(themes));
			opener = editor::ui::makeMenu();
			window->setContent(opener);
			WindowManager::get()->registerWindow(window);
			tick();

			WindowManager::get()->focus(window, opener);
			::hg::discard = WindowManager::get()->openPopup(window, menu, {}, {}, None, []() {});
			tick();
		}

		void TearDown() override {
			WindowManager::get()->unregisterWindow(window.get());
			window.reset();
			state.reset();
			WindowManager::destroy();
		}

		void tick() {
			const LayoutContext context { math::vec2 { 0.F }, math::vec2 { 480.F, 320.F }, 1.F };
			ReflowEngine::tick(state, window, clone(context));
		}

		EventReply press(const u32 key_, const u32 modifier_ = 0u) {
			auto reply = WindowManager::get()->route(
				window,
				::hg::engine::input::event::KeyboardEvent { key_, true, static_cast<u16>(modifier_) }
			);
			tick();
			return reply;
		}

		void moveOnto(ref<const sptr<Widget>> widget_) {
			const auto& box = widget_->getLayoutState();
			const auto at = box.layoutOffset + box.layoutSize * 0.5F;
			::hg::discard = WindowManager::get()->route(
				window,
				::hg::engine::input::event::MouseMoveEvent { math::fvec2 { at.x, at.y }, math::fvec2 { 0.F }, 0uL, 0uL }
			);
			tick();
		}

		void clickOutside() {
			for (const auto down : { true, false }) {
				::hg::discard = WindowManager::get()->route(
					window,
					::hg::engine::input::event::MouseButtonEvent { math::ivec2 { 470, 310 }, 1u, down, 0u }
				);
			}
			tick();
		}

		[[nodiscard]] bool focusIs(ref<const sptr<editor::ui::Menu>> menu_) const {
			return window->getFocusTarget() == static_cast<sptr<Widget>>(menu_);
		}

		[[nodiscard]] static Vector<size_t> lit(ref<const Vector<sptr<MenuItem>>> rows_) {
			const auto mask = static_cast<u8>(InteractiveStateFlagBits::eHover) |
				static_cast<u8>(InteractiveStateFlagBits::eSelected);
			auto result = Vector<size_t> {};
			for (auto idx = 0uz; idx < rows_.size(); ++idx) {
				const auto& content = *rows_[idx]->children()->begin();
				if ((content->styleStates().unwrap & mask) != 0u) {
					result.emplace_back(idx);
				}
			}
			return result;
		}

		[[nodiscard]] Vector<sptr<MenuItem>> subRows() const {
			auto result = Vector<sptr<MenuItem>> {};
			for (const auto& layer : window->layers()) {
				collect<MenuItem>(static_cast<sptr<Widget>>(layer->host.lock()), result);
			}
			result.erase(result.begin(), result.begin() + static_cast<ptrdiff_t>(rows.size()));
			return result;
		}
	};

	TEST_F(Menu, OnlyRowsWithSubItemsShowAnArrow) {
		ASSERT_EQ(rows.size(), 3uz);

		const auto arrow = textIn(static_cast<sptr<Widget>>(rows[1]), "\u203A"sv);

		ASSERT_NE(arrow, nullptr);
		const auto& row = rows[1]->getLayoutState();
		const auto& glyph = arrow->getLayoutState();
		EXPECT_FLOAT_EQ(glyph.layoutOffset.x + glyph.layoutSize.x, row.layoutOffset.x + row.layoutSize.x - 8.F);
		EXPECT_EQ(textIn(static_cast<sptr<Widget>>(rows[0]), "\u203A"sv), nullptr);
		EXPECT_EQ(textIn(static_cast<sptr<Widget>>(rows[2]), "\u203A"sv), nullptr);
	}

	TEST_F(Menu, ASubItemShowsItsIcon) {
		moveOnto(rows[1]);
		press(::hg::engine::input::key::right);
		const auto subs = subRows();
		ASSERT_EQ(subs.size(), 2uz);

		// only "Sub" has an icon, the rows come in no set order
		for (const auto& row : subs) {
			EXPECT_EQ(surfaceOf(row, EditorUiComponentNames::menuIcon) != nullptr, textIn(static_cast<sptr<Widget>>(row), "Sub"sv) != nullptr);
		}
	}

	TEST_F(ContextMenuV4, ArrowReplacesTheKeyTextOfASubmenuRow) {
		auto builder = MenuBuilder {};
		auto parent = builder.addItem("Parent"sv);
		parent.setTitle("Parent"sv).setShortcut("Ctrl P"sv);
		auto child = parent.addSubItem("Sub"sv);
		child.setTitle("Sub"sv);

		const auto built = builder.construct();

		EXPECT_NE(textIn(static_cast<sptr<Widget>>(built), "\u203A"sv), nullptr);
		EXPECT_EQ(textIn(static_cast<sptr<Widget>>(built), "Ctrl P"sv), nullptr);
	}

	TEST_F(Menu, KeysAndHoverSkipAHeading) {
		namespace key = ::hg::engine::input::key;
		const auto heading = textIn(static_cast<sptr<Widget>>(menu), "CREATE"sv);
		ASSERT_NE(heading, nullptr);
		ASSERT_EQ(rows.size(), 3uz);

		press(key::down);
		press(key::down);
		press(key::down);
		EXPECT_EQ(lit(rows), (Vector<size_t> { 2uz }));
		press(key::up);
		EXPECT_EQ(lit(rows), (Vector<size_t> { 1uz }));

		moveOnto(heading);

		EXPECT_EQ(lit(rows), (Vector<size_t> { 1uz }));
	}

	TEST_F(Menu, ArrowsAndEnterPick) {
		namespace key = ::hg::engine::input::key;

		press(key::up);
		EXPECT_EQ(lit(rows), (Vector<size_t> { 2uz }));
		press(key::down);
		EXPECT_EQ(lit(rows), (Vector<size_t> { 2uz }));
		press(key::up);
		press(key::up);
		press(key::up);
		EXPECT_EQ(lit(rows), (Vector<size_t> { 0uz }));
		press(key::enter);

		EXPECT_EQ(first, 1);
		EXPECT_FALSE(WindowManager::get()->hasOpenPopup(window.get()));
		EXPECT_TRUE(focusIs(opener));
	}

	TEST_F(Menu, MouseAndKeysShareOneHighlight) {
		namespace key = ::hg::engine::input::key;

		moveOnto(rows[2]);
		EXPECT_EQ(lit(rows), (Vector<size_t> { 2uz }));
		press(key::up);
		EXPECT_EQ(lit(rows), (Vector<size_t> { 1uz }));
		moveOnto(rows[0]);
		EXPECT_EQ(lit(rows), (Vector<size_t> { 0uz }));
		press(key::down);
		press(key::down);
		moveOnto(rows[0]);
		EXPECT_EQ(lit(rows), (Vector<size_t> { 0uz }));
	}

	TEST_F(Menu, ArrowsDoNotOpenSubmenu) {
		namespace key = ::hg::engine::input::key;

		press(key::down);
		press(key::down);

		EXPECT_EQ(lit(rows), (Vector<size_t> { 1uz }));
		EXPECT_EQ(window->layers().size(), 1uz);
	}

	TEST_F(Menu, RightOpensLeftCloses) {
		namespace key = ::hg::engine::input::key;
		press(key::down);
		press(key::down);

		press(key::right);
		ASSERT_EQ(window->layers().size(), 2uz);
		EXPECT_EQ(lit(subRows()), (Vector<size_t> { 0uz }));
		press(key::left);
		EXPECT_EQ(window->layers().size(), 1uz);
		EXPECT_EQ(lit(rows), (Vector<size_t> { 1uz }));
		EXPECT_FALSE(press(key::left).isConsumed());

		press(key::enter);
		ASSERT_EQ(window->layers().size(), 2uz);
		press(key::escape);
		EXPECT_EQ(window->layers().size(), 1uz);
		EXPECT_EQ(lit(rows), (Vector<size_t> { 1uz }));
		EXPECT_TRUE(focusIs(menu));

		press(key::enter);
		ASSERT_EQ(window->layers().size(), 2uz);
		press(key::enter);
		EXPECT_EQ(sub, 1);
		EXPECT_FALSE(WindowManager::get()->hasOpenPopup(window.get()));
	}

	TEST_F(Menu, RightOnARowWithoutSubmenuDoesNothing) {
		namespace key = ::hg::engine::input::key;
		press(key::down);

		EXPECT_FALSE(press(key::right).isConsumed());

		EXPECT_EQ(window->layers().size(), 1uz);
		EXPECT_EQ(lit(rows), (Vector<size_t> { 0uz }));
	}

	TEST_F(Menu, DownOnHoveredParentRow) {
		moveOnto(rows[1]);
		ASSERT_EQ(window->layers().size(), 2uz);
		EXPECT_TRUE(focusIs(menu));

		press(::hg::engine::input::key::down);

		EXPECT_EQ(lit(rows), (Vector<size_t> { 2uz }));
		EXPECT_EQ(window->layers().size(), 1uz);
		EXPECT_TRUE(focusIs(menu));
	}

	TEST_F(Menu, RightOnHoveredParentRow) {
		moveOnto(rows[1]);

		press(::hg::engine::input::key::right);

		ASSERT_EQ(window->layers().size(), 2uz);
		EXPECT_EQ(lit(subRows()), (Vector<size_t> { 0uz }));
	}

	TEST_F(Menu, EnterOnHoveredParentRow) {
		moveOnto(rows[1]);

		press(::hg::engine::input::key::enter);

		ASSERT_EQ(window->layers().size(), 2uz);
		EXPECT_EQ(lit(subRows()), (Vector<size_t> { 0uz }));
	}

	TEST_F(Menu, DownAfterReturningFromSubmenu) {
		moveOnto(rows[1]);
		moveOnto(subRows()[0]);
		moveOnto(rows[1]);

		press(::hg::engine::input::key::down);

		EXPECT_EQ(lit(rows), (Vector<size_t> { 2uz }));
	}

	TEST_F(Menu, DownInHoveredSubmenu) {
		moveOnto(rows[1]);
		EXPECT_TRUE(focusIs(menu));
		moveOnto(subRows()[0]);

		press(::hg::engine::input::key::down);

		ASSERT_EQ(window->layers().size(), 2uz);
		EXPECT_EQ(lit(subRows()), (Vector<size_t> { 1uz }));
	}

	TEST_F(Menu, LeftInHoveredThirdLevelReturnsToSecond) {
		namespace key = ::hg::engine::input::key;
		moveOnto(rows[1]);
		// The builder cannot order sub items, so the third level is added to whichever row is first.
		auto builder = MenuBuilder {};
		auto item = builder.addItem("Leaf"sv);
		item.setTitle("Leaf"sv);
		const auto leaf = builder.construct();
		subRows()[0]->setSubMenu(clone(leaf));
		moveOnto(subRows()[0]);
		const auto second = window->getFocusTarget();
		moveOnto(subRows()[2]);
		ASSERT_EQ(window->layers().size(), 3uz);
		ASSERT_TRUE(focusIs(leaf));

		press(key::left);
		EXPECT_EQ(window->getFocusTarget(), second);
		press(key::down);

		ASSERT_EQ(window->layers().size(), 2uz);
		EXPECT_EQ(window->getFocusTarget(), second);
		EXPECT_EQ(lit(subRows()), (Vector<size_t> { 1uz }));
	}

	TEST_F(Menu, EscInHoveredThirdLevelReturnsToSecond) {
		namespace key = ::hg::engine::input::key;
		moveOnto(rows[1]);
		// The builder cannot order sub items, so the third level is added to whichever row is first.
		auto builder = MenuBuilder {};
		auto item = builder.addItem("Leaf"sv);
		item.setTitle("Leaf"sv);
		const auto leaf = builder.construct();
		subRows()[0]->setSubMenu(clone(leaf));
		moveOnto(subRows()[0]);
		const auto second = window->getFocusTarget();
		moveOnto(subRows()[2]);
		ASSERT_EQ(window->layers().size(), 3uz);
		ASSERT_TRUE(focusIs(leaf));

		press(key::escape);
		EXPECT_EQ(window->getFocusTarget(), second);
		press(key::down);

		ASSERT_EQ(window->layers().size(), 2uz);
		EXPECT_EQ(window->getFocusTarget(), second);
		EXPECT_EQ(lit(subRows()), (Vector<size_t> { 0uz }));
	}

	TEST_F(Menu, ClosingHoveredSubmenuKeepsFocus) {
		namespace key = ::hg::engine::input::key;

		// Esc from the parent menu.
		moveOnto(rows[1]);
		EXPECT_TRUE(focusIs(menu));
		EXPECT_EQ(window->layers().size(), 2uz);
		press(key::escape);
		EXPECT_EQ(window->layers().size(), 1uz);
		EXPECT_TRUE(focusIs(menu));

		// Left from the submenu.
		moveOnto(rows[0]);
		moveOnto(rows[1]);
		moveOnto(subRows()[0]);
		press(key::left);
		EXPECT_EQ(window->layers().size(), 1uz);
		EXPECT_TRUE(focusIs(menu));

		// Hovering another row.
		moveOnto(rows[0]);
		moveOnto(rows[1]);
		moveOnto(rows[0]);
		EXPECT_EQ(window->layers().size(), 1uz);
		EXPECT_TRUE(focusIs(menu));

		moveOnto(rows[1]);
		EXPECT_TRUE(focusIs(menu));
		clickOutside();
		EXPECT_FALSE(WindowManager::get()->hasOpenPopup(window.get()));
		EXPECT_TRUE(focusIs(opener));
	}

	TEST_F(Menu, TabDoesNothing) {
		namespace key = ::hg::engine::input::key;
		namespace mod = ::hg::engine::input::mod;
		press(key::down);

		EXPECT_TRUE(press(key::tab).isConsumed());
		EXPECT_TRUE(press(key::tab, mod::shift).isConsumed());

		EXPECT_TRUE(focusIs(menu));
		EXPECT_EQ(lit(rows), (Vector<size_t> { 0uz }));
		EXPECT_FALSE(press(key::tab, mod::ctrl).isConsumed());
	}

	TEST_F(Menu, RowsFillTheMenu) {
		const auto width = menu->getLayoutState().layoutSize.x;
		ASSERT_FLOAT_EQ(width, 220.F);
		for (const auto& row : rows) {
			EXPECT_FLOAT_EQ(row->getLayoutState().layoutSize.x, width - 8.F);
			EXPECT_FLOAT_EQ(surfaceWidth(row), width - 8.F);
		}
	}

	TEST_F(Menu, SubMenuRowsFillTheSubMenu) {
		moveOnto(rows[1]);

		auto surfaces = Vector<sptr<uikit::Surface>> {};
		collect<uikit::Surface>(static_cast<sptr<Widget>>(window->layers().back()->host.lock()), surfaces);
		ASSERT_FALSE(surfaces.empty());
		ASSERT_EQ(surfaces.front()->component, "[Menu] > background");
		const auto width = surfaces.front()->getLayoutState().layoutSize.x;
		ASSERT_FLOAT_EQ(width, 220.F);
		for (const auto& row : subRows()) {
			EXPECT_FLOAT_EQ(row->getLayoutState().layoutSize.x, width - 8.F);
			EXPECT_FLOAT_EQ(surfaceWidth(row), width - 8.F);
		}
	}

	TEST_F(Menu, RightEndOfARowHoversAndPicks) {
		const auto& box = rows[0]->getLayoutState();
		const auto end = math::vec2 {
			menu->getLayoutState().layoutOffset.x + menu->getLayoutState().layoutSize.x - 5.F,
			box.layoutOffset.y + box.layoutSize.y * 0.5F
		};

		::hg::discard = WindowManager::get()->route(
			window,
			::hg::engine::input::event::MouseMoveEvent { math::fvec2 { end.x, end.y }, math::fvec2 { 0.F }, 0uL, 0uL }
		);
		tick();
		EXPECT_EQ(lit(rows), (Vector<size_t> { 0uz }));

		for (const auto down : { true, false }) {
			const auto at = math::ivec2 { static_cast<s32>(end.x), static_cast<s32>(end.y) };
			::hg::discard = WindowManager::get()->route(
				window,
				::hg::engine::input::event::MouseButtonEvent { at, 1u, down, 0u }
			);
		}
		EXPECT_EQ(first, 1);
	}

	// The open list of a dropdown under the editor theme.
	class DropdownRows :
		public Menu {
	protected:
		sptr<uikit::InputDropdown> dropdown;
		sptr<uikit::DropdownList> list;
		Vector<sptr<uikit::Stack>> listRows;

	protected:
		void open(ref<const sptr<Widget>> field_) {
			press(::hg::engine::input::key::escape);
			auto column = make_sptr<uikit::VerticalLayout>();
			column->addChild(field_);
			window->setContent(column);
			tick();
			WindowManager::get()->focus(window, dropdown);
			press(::hg::engine::input::key::enter);
			ASSERT_EQ(window->layers().size(), 1uz);

			const auto host = static_cast<sptr<Widget>>(window->layers().back()->host.lock());
			auto lists = Vector<sptr<uikit::DropdownList>> {};
			collect<uikit::DropdownList>(host, lists);
			ASSERT_EQ(lists.size(), 1uz);
			list = lists.front();

			auto stacks = Vector<sptr<uikit::Stack>> {};
			collect<uikit::Stack>(host, stacks);
			for (const auto& stack : stacks) {
				const auto surface = Cast<uikit::Surface>(stack->children()->front());
				if (surface != nullptr && surface->component == uikit::UikitComponentNames::dropdownRow) {
					listRows.emplace_back(stack);
				}
			}
			ASSERT_EQ(listRows.size(), 3uz);
		}

		// Without a font a label has no width, a minimum stands in for it.
		void widenLabel(const size_t row_, const f32 width_) {
			const auto text = (*listRows[row_]->children())[1];
			Cast<uikit::Text>(text)->set<attr::BoxLayout::minWidth>({ ReflowUnitType::eAbsolute, width_ });
			tick();
		}

		void expectFullRows() const {
			const auto width = list->getLayoutState().layoutSize.x - 8.F;
			for (const auto& row : listRows) {
				EXPECT_FLOAT_EQ(row->getLayoutState().layoutSize.x, width);
				EXPECT_FLOAT_EQ(row->children()->front()->getLayoutState().layoutSize.x, width);
			}
		}

		[[nodiscard]] math::vec2 rightEndOf(const size_t row_) const {
			const auto& box = listRows[row_]->getLayoutState();
			return math::vec2 {
				list->getLayoutState().layoutOffset.x + list->getLayoutState().layoutSize.x - 5.F,
				box.layoutOffset.y + box.layoutSize.y * 0.5F
			};
		}

		void TearDown() override {
			listRows.clear();
			list.reset();
			dropdown.reset();
			Menu::TearDown();
		}
	};

	TEST_F(DropdownRows, RowsFillTheList) {
		dropdown = uikit::makeInputDropdown(Vector<String> { "Point", "Spot", "Directional" });
		ASSERT_NO_FATAL_FAILURE(open(dropdown));

		widenLabel(0uz, 30.F);
		widenLabel(2uz, 70.F);

		expectFullRows();
	}

	TEST_F(DropdownRows, RowsFillTheUnitList) {
		dropdown = uikit::makeInputDropdown(Vector<String> { "lux", "lumen", "candela" });
		ASSERT_NO_FATAL_FAILURE(open(uikit::makeUnitField(uikit::makeInputFloat("m"), dropdown)));

		widenLabel(0uz, 10.F);
		widenLabel(2uz, 30.F);

		EXPECT_FLOAT_EQ(list->getLayoutState().layoutSize.x, 78.F);
		expectFullRows();
	}

	TEST_F(DropdownRows, LongLabelStillGrowsTheList) {
		dropdown = uikit::makeInputDropdown(Vector<String> { "lux", "lumen", "candela" });
		ASSERT_NO_FATAL_FAILURE(open(uikit::makeUnitField(uikit::makeInputFloat("m"), dropdown)));

		widenLabel(1uz, 200.F);

		EXPECT_GE(list->getLayoutState().layoutSize.x, 208.F);
		expectFullRows();
	}

	TEST_F(DropdownRows, RightEndOfARowHoversAndPicks) {
		dropdown = uikit::makeInputDropdown(Vector<String> { "Point", "Spot", "Directional" });
		ASSERT_NO_FATAL_FAILURE(open(dropdown));
		const auto end = rightEndOf(2uz);

		::hg::discard = WindowManager::get()->route(
			window,
			::hg::engine::input::event::MouseMoveEvent { math::fvec2 { end.x, end.y }, math::fvec2 { 0.F }, 0uL, 0uL }
		);
		tick();
		const auto lit = static_cast<bool>(listRows[2]->styleStates() & InteractiveStateFlagBits::eSelected);
		EXPECT_TRUE(lit);

		for (const auto down : { true, false }) {
			const auto at = math::ivec2 { static_cast<s32>(end.x), static_cast<s32>(end.y) };
			::hg::discard = WindowManager::get()->route(
				window,
				::hg::engine::input::event::MouseButtonEvent { at, 1u, down, 0u }
			);
		}
		EXPECT_EQ(dropdown->value(), 2u);
	}

	TEST_F(ContextMenuV4, SubMenuRowsShareTheRowLayout) {
		::hg::test::TestWindowManager::install();
		auto host = make_sptr<Window>();
		host->setClientSize(math::vec2 { 480.F, 320.F });
		WindowManager::get()->registerWindow(host);

		auto builder = MenuBuilder {};
		auto parent = builder.addItem("Parent"sv);
		parent.setTitle("Parent"sv);
		auto sub = parent.addSubItem("Sub"sv);
		sub.setTitle("Delete"sv).setShortcut("Del"sv).setDestructive(true);
		auto top = builder.construct();

		auto themes = Vector<theming::Theme> {};
		themes.emplace_back(makeEditorTheme({}));
		host->setProviderThemes(::hg::move(themes));
		host->setContent(top);
		auto hostState = ReflowState {};
		ReflowEngine::tick(hostState, host, clone(ctx));

		auto topRows = Vector<sptr<MenuItem>> {};
		collect<MenuItem>(static_cast<sptr<Widget>>(top), topRows);
		ASSERT_EQ(topRows.size(), 1uz);
		topRows.front()->invokeOnSelected(true);
		ReflowEngine::tick(hostState, host, clone(ctx));

		auto subRows = Vector<sptr<MenuItem>> {};
		auto title = sptr<uikit::Text> { nullptr };
		auto shortcut = sptr<uikit::Text> { nullptr };
		for (const auto& layer : host->layers()) {
			const auto layerHost = static_cast<sptr<Widget>>(layer->host.lock());
			collect<MenuItem>(layerHost, subRows);
			if (title == nullptr) {
				title = textIn(layerHost, "Delete"sv);
			}
			if (shortcut == nullptr) {
				shortcut = textIn(layerHost, "Del"sv);
			}
		}
		ASSERT_EQ(subRows.size(), 1uz);
		EXPECT_FLOAT_EQ(subRows.front()->getLayoutState().layoutSize.y, 26.F);
		ASSERT_NE(shortcut, nullptr);
		ASSERT_NE(title, nullptr);
		EXPECT_EQ(title->getStyleAttributes().valueOf<attr::TextStyle::color>(), editorTokens.semantic.dangerText);

		topRows.front()->invokeOnSelected(false);
		WindowManager::get()->unregisterWindow(host.get());
		host.reset();
		WindowManager::destroy();
	}

	/**/

	namespace {
		template <class T_>
		void collect(ref<const sptr<Widget>> from_, ref<Vector<sptr<T_>>> out_) {
			if (from_ == nullptr) {
				return;
			}

			if (auto hit = Cast<T_>(from_)) {
				out_.push_back(::hg::move(hit));
			}

			if (const auto children = from_->children(); children != nullptr) {
				for (const auto& child : *children) {
					collect<T_>(child, out_);
				}
			}
		}

		sptr<uikit::Text> textIn(ref<const sptr<Widget>> from_, const StringView text_) {
			auto texts = Vector<sptr<uikit::Text>> {};
			collect<uikit::Text>(from_, texts);

			for (auto& text : texts) {
				if (text->getText() == text_) {
					return text;
				}
			}

			return nullptr;
		}

		f32 surfaceWidth(ref<const sptr<MenuItem>> row_) {
			auto surfaces = Vector<sptr<uikit::Surface>> {};
			collect<uikit::Surface>(static_cast<sptr<Widget>>(row_), surfaces);
			return surfaces.empty() ? 0.F : surfaces.front()->getLayoutState().layoutSize.x;
		}
	}
}
