#include "pch.h"

/**/

#include <Editor.UI.Theme/EditorTheme.hpp>
#include <Editor.UI.Theme/EditorTokens.hpp>
#include <Engine.Common/__macro.hpp>

#include "TestWindowManager.hpp"

import Editor.UI;
import Engine.Common;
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
			menu = builder.construct();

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
			EXPECT_FLOAT_EQ(text->getLayoutState().layoutOffset.x - row->getLayoutState().layoutOffset.x, 10.F + 16.F + 8.F);
		}
	}

	TEST_F(ContextMenuV4, ShortcutSitsRightAligned) {
		ASSERT_EQ(rows.size(), 2uz);
		const auto shortcut = textIn(menuWidget(), "Ctrl C"sv);
		ASSERT_NE(shortcut, nullptr);
		const auto& row = rows[0]->getLayoutState();
		const auto& key = shortcut->getLayoutState();
		EXPECT_FLOAT_EQ(key.layoutOffset.x + key.layoutSize.x, row.layoutOffset.x + row.layoutSize.x - 10.F);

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
		EXPECT_FLOAT_EQ(line.layoutOffset.x - menu->getLayoutState().layoutOffset.x, 4.F + 4.F);
		EXPECT_FLOAT_EQ(line.layoutSize.y, 1.F);
		const auto& menuState = menu->getLayoutState();
		EXPECT_FLOAT_EQ(
			(menuState.layoutOffset.x + menuState.layoutSize.x) - (line.layoutOffset.x + line.layoutSize.x),
			4.F + 4.F
		);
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

	namespace {
		template <class T_>
		void collect(ref<const sptr<Widget>> from_, ref<Vector<sptr<T_>>> out_) {
			if (from_ == nullptr) {
				return;
			}

			if (auto hit = std::dynamic_pointer_cast<T_>(from_)) {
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
	}
}
