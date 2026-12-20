#include "pch.h"

/**/

#include <Editor.UI.Theme/EditorTheme.hpp>
#include <Editor.UI.Theme/EditorTokens.hpp>

import Engine.Common;
import Engine.Reflow;
import Engine.Reflow.Uikit;
import std;

using namespace hg::engine::reflow;
using namespace hg;

namespace hg::test {
	namespace {
		struct KitLayout :
			public testing::Test {
			ReflowState state;
			LayoutContext ctx {
				.localOffset = math::vec2 { 0.F },
				.localSize = math::vec2 { 40.F, 120.F },
				.localScale = 1.F
			};

			void mount(ref<const sptr<Widget>> content_) {
				auto themes = Vector<theming::Theme> {};
				themes.emplace_back(editor::ui::makeEditorTheme({}));

				auto provider = make_sptr<uikit::ThemeProvider>();
				provider->setChild(content_);
				provider->setProviderThemes(::hg::move(themes));
				provider->cascadeContextChange(false);

				ReflowEngine::tick(state, provider, clone(ctx));
			}
		};
	}

	TEST_F(KitLayout, ButtonKeepsHeightAndDoesNotShrink) {
		auto row = make_sptr<uikit::HorizontalLayout>();
		auto regular = uikit::makeKitButton(uikit::KitButtonOptions { .label = "A long label which cannot fit" });
		auto small = uikit::makeKitButton(
			uikit::KitButtonOptions { .size = uikit::ButtonSize::eSmall, .label = "A long label which cannot fit" }
		);
		row->addChild(regular);
		row->addChild(small);

		mount(row);

		EXPECT_FLOAT_EQ(regular->getLayoutState().layoutSize.y, 28.F);
		EXPECT_FLOAT_EQ(small->getLayoutState().layoutSize.y, 24.F);
		EXPECT_FLOAT_EQ(regular->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);
		EXPECT_FLOAT_EQ(small->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);

		/* Unit tests run without a font, so the attributes are the only net for the label and the pinned surface. */
		for (const auto& [button, height] : { std::pair { regular, 28.F }, std::pair { small, 24.F } }) {
			const auto& parts = *button->children();
			const auto surface = std::dynamic_pointer_cast<uikit::Surface>(parts[0]);
			ASSERT_NE(surface, nullptr);
			EXPECT_FLOAT_EQ(surface->getLayoutAttributes().valueOf<attr::BoxLayout::minHeight>().value, height);
			EXPECT_FLOAT_EQ(surface->getLayoutAttributes().valueOf<attr::BoxLayout::maxHeight>().value, height);

			const auto contentRow = parts[1];
			const auto label = std::dynamic_pointer_cast<uikit::Text>((*contentRow->children())[1]);
			ASSERT_NE(label, nullptr);
			EXPECT_EQ(label->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);
			EXPECT_FLOAT_EQ(label->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);
		}
	}

	TEST_F(KitLayout, ButtonIconSitsBetweenThemedPaddingAndGap) {
		auto button = uikit::makeKitButton(
			uikit::KitButtonOptions { .label = "A", .icon = make_sptr<uikit::Surface>() }
		);
		auto row = make_sptr<uikit::HorizontalLayout>();
		row->addChild(button);

		mount(row);

		const auto& content = *(*button->children())[1]->children();
		ASSERT_EQ(content.size(), 5uz);

		const auto widthOf = [&](const std::size_t idx_) {
			return std::dynamic_pointer_cast<uikit::Surface>(content[idx_])->getLayoutAttributes().valueOf<attr::BoxLayout::minWidth>().value;
		};
		EXPECT_FLOAT_EQ(widthOf(0uz), editor::ui::editorTokens.size.buttonPad);
		EXPECT_FLOAT_EQ(widthOf(2uz), editor::ui::editorTokens.size.buttonIconGap);
		EXPECT_FLOAT_EQ(widthOf(4uz), editor::ui::editorTokens.size.buttonPad);
	}
}
