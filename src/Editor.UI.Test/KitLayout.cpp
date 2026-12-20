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

	TEST_F(KitLayout, LabelsKeepTheirSize) {
		ctx.localSize = math::vec2 { 10.F, 120.F };

		auto row = make_sptr<uikit::HorizontalLayout>();
		auto chip = uikit::makeChip("A chip which cannot fit", true);
		auto kbd = uikit::makeKbd("Ctrl K");
		auto badge = uikit::makeBadge("warn", uikit::Tone::eWarn);
		auto dot = uikit::makeDot(uikit::Tone::eOk);
		row->addChild(chip);
		row->addChild(kbd);
		row->addChild(badge);
		row->addChild(dot);

		mount(row);

		EXPECT_FLOAT_EQ(chip->getLayoutState().layoutSize.y, 22.F);
		EXPECT_FLOAT_EQ(dot->getLayoutState().layoutSize.x, 6.F);
		EXPECT_FLOAT_EQ(dot->getLayoutState().layoutSize.y, 6.F);
		EXPECT_FLOAT_EQ(dot->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);

		/* Unit tests run without a font, so the attributes are the only net for the label text. */
		for (const auto& stack : { chip, kbd, badge }) {
			EXPECT_FLOAT_EQ(stack->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);

			const auto label = std::dynamic_pointer_cast<uikit::Text>((*stack->children())[1]);
			ASSERT_NE(label, nullptr);
			EXPECT_NE(label->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eWrap);
			EXPECT_FLOAT_EQ(label->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);
		}

		const auto chipSurface = std::dynamic_pointer_cast<uikit::Surface>((*chip->children())[0]);
		ASSERT_NE(chipSurface, nullptr);
		EXPECT_FLOAT_EQ(chipSurface->getLayoutAttributes().valueOf<attr::BoxLayout::minHeight>().value, 22.F);
		EXPECT_FLOAT_EQ(chipSurface->getLayoutAttributes().valueOf<attr::BoxLayout::maxHeight>().value, 22.F);
	}

	TEST_F(KitLayout, NoticeWrapsItsText) {
		auto notice = uikit::makeNotice("A notice text which is far too long for one line", uikit::Tone::eWarn);

		mount(notice);

		const auto column = std::dynamic_pointer_cast<uikit::VerticalLayout>((*notice->children())[1]);
		ASSERT_NE(column, nullptr);
		const auto row = std::dynamic_pointer_cast<uikit::HorizontalLayout>((*column->children())[1]);
		ASSERT_NE(row, nullptr);
		const auto label = std::dynamic_pointer_cast<uikit::Text>((*row->children())[1]);
		ASSERT_NE(label, nullptr);
		EXPECT_EQ(label->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eWrap);
		EXPECT_FLOAT_EQ(label->getLayoutAttributes().valueOf<attr::BoxLayout::widthGrow>(), 1.F);
		EXPECT_NE(label->getLayoutAttributes().valueOf<attr::BoxLayout::widthShrink>(), 0.F);

		EXPECT_FLOAT_EQ(notice->getLayoutAttributes().valueOf<attr::BoxLayout::widthGrow>(), 1.F);
		EXPECT_FLOAT_EQ(column->getLayoutAttributes().get<attr::BoxLayout::widthGrow>(), 1.F);
		EXPECT_FLOAT_EQ(row->getLayoutAttributes().get<attr::BoxLayout::widthGrow>(), 1.F);

		const auto expectAutoHeight = [](const auto& part_) {
			EXPECT_EQ(part_->getLayoutAttributes().template valueOf<attr::BoxLayout::maxHeight>().type, ReflowUnitType::eAuto);
		};
		expectAutoHeight(notice);
		expectAutoHeight(label);

		EXPECT_FLOAT_EQ(notice->getLayoutAttributes().valueOf<attr::BoxLayout::heightShrink>(), 0.F);
	}

	TEST_F(KitLayout, NoticeIconSitsBetweenThemedPaddingAndGap) {
		const auto& t = editor::ui::editorTokens;
		auto icon = make_sptr<uikit::Surface>();
		auto notice = uikit::makeNotice("Text", uikit::Tone::eInfo, icon);

		mount(notice);

		const auto column = std::dynamic_pointer_cast<uikit::VerticalLayout>((*notice->children())[1]);
		ASSERT_NE(column, nullptr);
		const auto& rows = *column->children();
		ASSERT_EQ(rows.size(), 3uz);
		const auto spacerOf = [](const SharedPtr<Widget>& widget_) {
			return std::dynamic_pointer_cast<uikit::Surface>(widget_);
		};
		EXPECT_FLOAT_EQ(spacerOf(rows[0])->getLayoutAttributes().valueOf<attr::BoxLayout::minHeight>().value, t.size.noticePadY);
		EXPECT_FLOAT_EQ(spacerOf(rows[2])->getLayoutAttributes().valueOf<attr::BoxLayout::minHeight>().value, t.size.noticePadY);

		const auto& parts = *rows[1]->children();
		ASSERT_EQ(parts.size(), 5uz);
		EXPECT_EQ(parts[1], icon);
		EXPECT_NE(std::dynamic_pointer_cast<uikit::Text>(parts[3]), nullptr);
		const auto widthOf = [&](const std::size_t index_) {
			return spacerOf(parts[index_])->getLayoutAttributes().valueOf<attr::BoxLayout::minWidth>().value;
		};
		EXPECT_FLOAT_EQ(widthOf(0uz), t.size.noticePadX);
		EXPECT_FLOAT_EQ(widthOf(2uz), t.size.noticeIconGap);
		EXPECT_FLOAT_EQ(widthOf(4uz), t.size.noticePadX);
	}

	TEST_F(KitLayout, SegmentItemsShareWidthEqually) {
		const auto& t = editor::ui::editorTokens;

		for (const auto width : { 300.F, 120.F }) {
			ctx.localSize = math::vec2 { width, 120.F };
			auto group = uikit::makeSegmentGroup(Vector<String> { "Local", "World", "Parent" });

			mount(group);

			const auto row = std::dynamic_pointer_cast<uikit::HorizontalLayout>((*group->children())[1]);
			ASSERT_NE(row, nullptr);
			const auto& parts = *row->children();
			ASSERT_EQ(parts.size(), 7uz);

			auto sum = 0.F;
			for (const auto index : { 1uz, 3uz, 5uz }) {
				const auto& state = parts[index]->getLayoutState();
				EXPECT_FLOAT_EQ(state.layoutSize.x, parts[1]->getLayoutState().layoutSize.x);
				EXPECT_FLOAT_EQ(state.layoutSize.y, t.size.control - 2.F * (t.size.segmentPad + t.size.border));
				sum += state.layoutSize.x;

				const auto item = std::dynamic_pointer_cast<uikit::Stack>(parts[index]);
				ASSERT_NE(item, nullptr);
				const auto& attrs = item->getLayoutAttributes();
				EXPECT_FLOAT_EQ(attrs.valueOf<attr::BoxLayout::widthGrow>(), 1.F);
				EXPECT_FLOAT_EQ(attrs.valueOf<attr::BoxLayout::widthShrink>(), 1.F);
				EXPECT_FLOAT_EQ(attrs.valueOf<attr::BoxLayout::minWidth>().value, 0.F);
				EXPECT_EQ(attrs.valueOf<attr::BoxLayout::minWidth>().type, ReflowUnitType::eAbsolute);

				const auto text = std::dynamic_pointer_cast<uikit::Text>((*item->children())[1]);
				ASSERT_NE(text, nullptr);
				EXPECT_EQ(text->getStyleAttributes().valueOf<attr::TextStyle::textWrap>(), ReflowWrap::eNoWrap);
				EXPECT_EQ(text->getStyleAttributes().valueOf<attr::TextStyle::textEllipse>(), 1uL);
				EXPECT_FLOAT_EQ(text->getLayoutAttributes().valueOf<attr::BoxLayout::widthGrow>(), 1.F);
			}

			const auto inset = 2.F * (t.size.segmentPad + t.size.border);
			EXPECT_FLOAT_EQ(sum + 2.F * t.size.segmentGap + inset, width);
			EXPECT_FLOAT_EQ(group->getLayoutState().layoutSize.x, width);
		}
	}
}
